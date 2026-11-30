/**
 * ============================================================================
 * TRANQI TRANSIT - VALIDADOR EMBEBIDO ESP32
 * Archivo: blacklist_sync.h (v3.0 - Streaming hacia MicroSD sin desbordar Stack)
 * Descripción: Módulo de sincronización dual de la Lista Negra (US-11)
 *
 * Implementa los 3 mecanismos de actualización definidos por el backend:
 *
 *  A. HTTP Polling periódico  -> GET /api/v1/blacklist/sync?localVersion=N
 *       - Respuesta isFullSnapshot=true -> Streaming directo de `cards` a MicroSD + Bloom Filter
 *       - Respuesta isFullSnapshot=false -> Delta {add:[...], remove:[...]} con persistencia en SD
 *       - Si localVersion == newVersion -> sin cambios (sin-operación)
 *       - Rate Limit del backend: máximo 60 req/min (responde 429 si se excede)
 *
 *  B. MQTT Push urgente       -> Tópico /flota/listanegra/urgente
 *       - Bloqueo (BLOCK) o desbloqueo (REMOVE) inmediato en RAM + MicroSD
 * ============================================================================
 */

#ifndef TRANQI_BLACKLIST_SYNC_H
#define TRANQI_BLACKLIST_SYNC_H

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "config.h"
#include "blacklist_manager.h"

class BlacklistSync {
private:
    BlacklistManager& blacklistMgr;
    unsigned long lastPollMs = 0;
    bool hasSyncedOnce = false;
    const unsigned long POLL_INTERVAL_MS = BLACKLIST_POLL_INTERVAL_MS;

    static constexpr const char* MQTT_TOPIC_URGENT = MQTT_TOPIC_BLACKLIST_URGENT;

public:
    explicit BlacklistSync(BlacklistManager& mgr) : blacklistMgr(mgr) {}

    void begin() {
        Serial.printf("[BL-SYNC] Sincronización de Lista Negra US-11 activa (Storage: %s).\n",
                      blacklistMgr.isSdReady() ? "MicroSD" : "RAM");
        Serial.printf("[BL-SYNC] Poll HTTP cada %lu segundos -> %s%s\n",
                      POLL_INTERVAL_MS / 1000, BACKEND_BASE_URL, BLACKLIST_SYNC_ENDPOINT);
        Serial.printf("[BL-SYNC] Tópico MQTT urgente: %s\n", MQTT_TOPIC_URGENT);
        lastPollMs = 0;
        hasSyncedOnce = false;
    }

    // Llamar en el loop() del sketch principal
    void tick() {
        if (WiFi.status() != WL_CONNECTED) return;
        if (hasSyncedOnce && (millis() - lastPollMs < POLL_INTERVAL_MS)) return;

        lastPollMs = millis();
        hasSyncedOnce = true;
        pollBackend();
    }

    // Forzar poll inmediato desde la consola (comando SYNCBL) o comando MQTT
    void forceSync() {
        if (WiFi.status() != WL_CONNECTED) {
            Serial.println("[BL-SYNC] No hay Wi-Fi. Sync abortado.");
            return;
        }
        lastPollMs = millis();
        hasSyncedOnce = true;
        pollBackend();
    }

    // -------------------------------------------------------------------------
    // MODO A: HTTP Polling -> GET /api/v1/blacklist/sync?localVersion=N
    // -------------------------------------------------------------------------
    void pollBackend() {
        HTTPClient http;
        String url = String(BACKEND_BASE_URL) + BLACKLIST_SYNC_ENDPOINT
                     + "?localVersion=" + String(blacklistMgr.getLocalVersion());

        http.begin(url);
        http.setTimeout(8000);
        int httpCode = http.GET();

        if (httpCode == 429) {
            Serial.println("[BL-SYNC] Respuesta 429 Too Many Requests. Esperar al próximo ciclo.");
            http.end();
            return;
        }

        if (httpCode != 200) {
            Serial.printf("[BL-SYNC] Error HTTP en sync: %d\n", httpCode);
            http.end();
            return;
        }

        String body = http.getString();
        http.end();

        Serial.printf("[BL-SYNC] Respuesta recibida (%d bytes). Procesando...\n", body.length());
        parseAndApplySyncResponse(body);
    }

    // -------------------------------------------------------------------------
    // Parsear el JSON BlacklistSyncResponseDTO y aplicar en streaming (0 arrays en stack)
    // -------------------------------------------------------------------------
    void parseAndApplySyncResponse(const String& json) {
        DynamicJsonDocument doc(16384);
        DeserializationError err = deserializeJson(doc, json);
        if (err) {
            Serial.printf("[BL-SYNC] Error parseando JSON: %s\n", err.c_str());
            return;
        }

        long newVersion = doc["newVersion"] | 0L;
        bool isFullSnapshot = doc["isFullSnapshot"] | false;

        // Sin cambios si la versión ya es la misma
        if (newVersion == blacklistMgr.getLocalVersion() && !isFullSnapshot) {
            Serial.println("[BL-SYNC] Sin cambios. Lista Negra ya está al día.");
            return;
        }

        if (isFullSnapshot) {
            // ---- MODO A-1: Full Snapshot (Streaming directo a RAM + MicroSD) ----
            Serial.println("[BL-SYNC] Full Snapshot recibido. Reconstruyendo lista negra en MicroSD...");
            blacklistMgr.beginFullSnapshot();

            JsonArray cards = doc["cards"].as<JsonArray>();
            if (!cards.isNull()) {
                for (JsonObject c : cards) {
                    String cid = c["cardId"].as<String>();
                    String reason = c["reason"] | "DEBT";
                    if (cid.length() > 0) {
                        blacklistMgr.addSnapshotEntry(cid, reason, newVersion);
                    }
                }
            }
            blacklistMgr.commitFullSnapshot(newVersion);
        } else {
            // ---- MODO A-2: Delta Incremental (Streaming directo) ----------------
            JsonObject changes = doc["changes"];
            if (changes.isNull()) {
                blacklistMgr.commitDelta(newVersion, 0, 0);
                return;
            }

            JsonArray addArr    = changes["add"].as<JsonArray>();
            JsonArray removeArr = changes["remove"].as<JsonArray>();

            int addCount = 0;
            int removeCount = 0;

            // Primero procesar los REMOVE (US-11: tarjetas que saldaron su deuda)
            if (!removeArr.isNull()) {
                for (JsonVariant v : removeArr) {
                    String id = v.as<String>();
                    if (id.length() > 0) {
                        blacklistMgr.applyDeltaRemove(id);
                        removeCount++;
                    }
                }
            }

            // Luego aplicar los ADD
            if (!addArr.isNull()) {
                for (JsonVariant v : addArr) {
                    String id = v.as<String>();
                    if (id.length() > 0) {
                        blacklistMgr.applyDeltaAdd(id, "DEBT", newVersion);
                        addCount++;
                    }
                }
            }

            blacklistMgr.commitDelta(newVersion, addCount, removeCount);
        }
    }

    // -------------------------------------------------------------------------
    // MODO B: Procesar evento MQTT urgente (/flota/listanegra/urgente)
    // Payload MQTT esperado:
    //   {"action":"BLOCK","cardId":"TRK-5001","reason":"FRAUD","version":106}
    //   {"action":"REMOVE","cardId":"TRK-5001","version":107}
    // -------------------------------------------------------------------------
    void onMqttUrgentEvent(const String& mqttPayload) {
        Serial.printf("[BL-SYNC][MQTT] Evento urgente recibido: %s\n", mqttPayload.c_str());

        DynamicJsonDocument doc(512);
        DeserializationError err = deserializeJson(doc, mqttPayload);
        if (err) {
            Serial.printf("[BL-SYNC][MQTT] Error parseando payload MQTT: %s\n", err.c_str());
            return;
        }

        String action  = doc["action"]  | "";
        String cardId  = doc["cardId"]  | "";
        String reason  = doc["reason"]  | "FRAUD";
        long version   = doc["version"] | (blacklistMgr.getLocalVersion() + 1);

        action.toUpperCase();

        if (action == "BLOCK" && cardId.length() > 0) {
            blacklistMgr.applyUrgentBlock(cardId, reason, version);
        } else if (action == "REMOVE" && cardId.length() > 0) {
            blacklistMgr.applyUrgentRemove(cardId, version);
        } else {
            Serial.printf("[BL-SYNC][MQTT] Acción MQTT desconocida: '%s'\n", action.c_str());
        }
    }

    const char* getMqttTopic() const {
        return MQTT_TOPIC_URGENT;
    }
};

#endif // TRANQI_BLACKLIST_SYNC_H
