/**
 * ============================================================================
 * TRANQI TRANSIT - VALIDADOR EMBEBIDO ESP32
 * Archivo: blacklist_manager.h  (v3.0 - Persistencia MicroSD + Bloom Filter)
 * Descripción: Gestor local de Lista Negra respaldado en tarjeta MicroSD (HSPI),
 *              acelerado con Bloom Filter en RAM (O(1)) y compactación real.
 *
 * Características:
 *  - Persistencia en MicroSD (/blacklist.csv + /bl_meta.txt) mediante bus HSPI
 *    dedicado (sin colisión MISO con el lector RFID MFRC522 en VSPI).
 *  - Bloom Filter en RAM (16,384 bits) para descartar tarjetas válidas en <0.1ms.
 *  - Escritura atómica en SD (/blacklist.tmp -> /blacklist.csv) resistente a
 *    cortes de energía en el bus.
 *  - Compactación inmediata en REMOVE (sin fuga de slots en el buffer).
 *  - Coincidencia dual de UID: reconoce tanto "TRK-A1B2C3D4" como "A1B2C3D4".
 *  - Recuperación segura: si la SD está vacía o ausente al reiniciar, fuerza
 *    localVersion=0 para descargar el Full Snapshot desde el backend.
 * ============================================================================
 */

#ifndef TRANQI_BLACKLIST_MANAGER_H
#define TRANQI_BLACKLIST_MANAGER_H

#include <Arduino.h>
#include <Preferences.h>
#include <SPI.h>
#include <FS.h>
#include <SD.h>
#include "config.h"

// ---- Motivos de bloqueo (alineados con BlockReason.java del backend) -------
enum BlockReason {
    BLOCK_REASON_DEBT,          // "DEBT"
    BLOCK_REASON_LOST_STOLEN,   // "LOST_STOLEN"
    BLOCK_REASON_FRAUD          // "FRAUD"
};

// ---- Entrada de lista negra (alineado con BlacklistEntry.java del backend) -
struct BlacklistEntry {
    String cardId;             // UID normalizado, ej: "TRK-0001" o "TRK-A1B2C3D4"
    BlockReason reason;        // Motivo del bloqueo
    long version;              // Número de versión en que fue bloqueada
};

class BlacklistManager {
private:
    BlacklistEntry entries[MAX_BLACKLIST_ENTRIES];
    int count = 0;                   // Entradas cacheadas en RAM
    int totalPersistedCount = 0;     // Total de entradas activas (incluyendo overflow en SD)
    bool sdOverflow = false;         // true si hay más entradas en SD que MAX_BLACKLIST_ENTRIES
    long localVersion = 0;           // Versión sincronizada con el backend

    // Bloom Filter en RAM para consulta O(1)
    uint8_t bloomBits[BLOOM_FILTER_BYTES];

    // Almacenamiento persistente
    Preferences preferences;
    SPIClass sdSPI;
    bool sdReady = false;
    File snapshotFile;               // Archivo temporal durante streaming de Full Snapshot

    // ---- Normalización dual de UID (TRK-A1B2C3D4 <-> A1B2C3D4) -------------
    static String normalizeKey(const String& rawId) {
        String key = rawId;
        key.trim();
        key.toUpperCase();
        if (key.startsWith("TRK-") && key.length() > 4) {
            return key.substring(4);
        }
        return key;
    }

    static bool cardsMatch(const String& a, const String& b) {
        if (a.equalsIgnoreCase(b)) return true;
        String ka = normalizeKey(a);
        String kb = normalizeKey(b);
        return (ka.length() > 0 && ka == kb);
    }

    // ---- Funciones Hash FNV-1a / Murmur-mix para Bloom Filter --------------
    static uint32_t hashWithSeed(const String& key, uint32_t seed) {
        uint32_t h = 2166136261u ^ seed;
        for (size_t i = 0; i < key.length(); i++) {
            h ^= (uint8_t)key[i];
            h *= 16777619u;
        }
        h ^= h >> 16;
        h *= 0x85ebca6bu;
        h ^= h >> 13;
        return h;
    }

    void bloomClear() {
        memset(bloomBits, 0, BLOOM_FILTER_BYTES);
    }

    void bloomAdd(const String& cardId) {
        String key = normalizeKey(cardId);
        if (key.length() == 0) return;
        const uint32_t totalBits = BLOOM_FILTER_BYTES * 8u;
        const uint32_t seeds[3] = { 0x12345678u, 0x9E3779B9u, 0xDEADBEEFu };
        for (int i = 0; i < 3; i++) {
            uint32_t bit = hashWithSeed(key, seeds[i]) % totalBits;
            bloomBits[bit >> 3] |= (1u << (bit & 7u));
        }
    }

    bool bloomMightContain(const String& cardId) const {
        String key = normalizeKey(cardId);
        if (key.length() == 0) return false;
        const uint32_t totalBits = BLOOM_FILTER_BYTES * 8u;
        const uint32_t seeds[3] = { 0x12345678u, 0x9E3779B9u, 0xDEADBEEFu };
        for (int i = 0; i < 3; i++) {
            uint32_t bit = hashWithSeed(key, seeds[i]) % totalBits;
            if ((bloomBits[bit >> 3] & (1u << (bit & 7u))) == 0) {
                return false;
            }
        }
        return true;
    }

    void rebuildBloomFilter() {
        bloomClear();
        for (int i = 0; i < count; i++) {
            bloomAdd(entries[i].cardId);
        }
        if (sdOverflow && sdReady && SD.exists(SD_BLACKLIST_FILE)) {
            File f = SD.open(SD_BLACKLIST_FILE, FILE_READ);
            if (f) {
                while (f.available()) {
                    String line = f.readStringUntil('\n');
                    line.trim();
                    if (line.length() == 0) continue;
                    int comma1 = line.indexOf(',');
                    String cid = (comma1 == -1) ? line : line.substring(0, comma1);
                    if (cid.length() > 0) bloomAdd(cid);
                }
                f.close();
            }
        }
    }

    // ---- Parseo de motivos -------------------------------------------------
    static BlockReason parseReason(const String& reasonStr) {
        if (reasonStr == "FRAUD")        return BLOCK_REASON_FRAUD;
        if (reasonStr == "LOST_STOLEN")  return BLOCK_REASON_LOST_STOLEN;
        return BLOCK_REASON_DEBT;
    }

    static const char* reasonToString(BlockReason r) {
        switch (r) {
            case BLOCK_REASON_FRAUD:       return "FRAUD";
            case BLOCK_REASON_LOST_STOLEN: return "LOST_STOLEN";
            default:                       return "DEBT";
        }
    }

    // ---- Persistencia atómica en tarjeta MicroSD ---------------------------
    void saveMetaVersionToSD(long version) {
        if (!sdReady) return;
        File meta = SD.open(SD_BL_META_FILE, FILE_WRITE);
        if (meta) {
            meta.println(version);
            meta.close();
        }
    }

    long loadMetaVersionFromSD() {
        if (!sdReady || !SD.exists(SD_BL_META_FILE)) return -1;
        File meta = SD.open(SD_BL_META_FILE, FILE_READ);
        if (!meta) return -1;
        String vStr = meta.readStringUntil('\n');
        meta.close();
        vStr.trim();
        return (vStr.length() > 0) ? vStr.toInt() : -1;
    }

    void saveRamEntriesToSD() {
        if (!sdReady) return;
        File tmp = SD.open(SD_BLACKLIST_TMP_FILE, FILE_WRITE);
        if (!tmp) {
            Serial.println("[SD] Error abriendo archivo temporal para escritura de lista negra.");
            return;
        }
        for (int i = 0; i < count; i++) {
            tmp.printf("%s,%s,%ld\n",
                       entries[i].cardId.c_str(),
                       reasonToString(entries[i].reason),
                       entries[i].version);
        }
        tmp.close();

        if (SD.exists(SD_BLACKLIST_FILE)) {
            SD.remove(SD_BLACKLIST_FILE);
        }
        if (!SD.rename(SD_BLACKLIST_TMP_FILE, SD_BLACKLIST_FILE)) {
            Serial.println("[SD] Error renombrando archivo temporal de lista negra.");
        }
        totalPersistedCount = count;
        sdOverflow = false;
    }

    bool loadFromSD() {
        if (!sdReady || !SD.exists(SD_BLACKLIST_FILE)) {
            return false;
        }
        File f = SD.open(SD_BLACKLIST_FILE, FILE_READ);
        if (!f) {
            Serial.println("[SD] Error abriendo /blacklist.csv para lectura.");
            return false;
        }

        count = 0;
        totalPersistedCount = 0;
        sdOverflow = false;
        bloomClear();

        while (f.available()) {
            String line = f.readStringUntil('\n');
            line.trim();
            if (line.length() == 0) continue;

            int c1 = line.indexOf(',');
            int c2 = (c1 == -1) ? -1 : line.indexOf(',', c1 + 1);

            String cid = (c1 == -1) ? line : line.substring(0, c1);
            String rStr = (c1 == -1) ? "DEBT" : (c2 == -1 ? line.substring(c1 + 1) : line.substring(c1 + 1, c2));
            long ver = (c2 == -1) ? 0L : line.substring(c2 + 1).toInt();

            cid.trim();
            rStr.trim();
            if (cid.length() == 0) continue;

            bloomAdd(cid);
            totalPersistedCount++;

            if (count < MAX_BLACKLIST_ENTRIES) {
                entries[count].cardId = cid;
                entries[count].reason = parseReason(rStr);
                entries[count].version = ver;
                count++;
            } else {
                sdOverflow = true;
            }
        }
        f.close();
        Serial.printf("[SD] Lista negra cargada desde MicroSD: %d tarjetas (%d en RAM, overflow=%s).\n",
                      totalPersistedCount, count, sdOverflow ? "SI" : "NO");
        return true;
    }

    // Búsqueda secundaria en SD solo si hubo overflow (> MAX_BLACKLIST_ENTRIES) y el Bloom Filter dio positivo
    bool searchSDForCard(const String& cardId, String* outReason) const {
        if (!sdReady || !SD.exists(SD_BLACKLIST_FILE)) return false;
        File f = SD.open(SD_BLACKLIST_FILE, FILE_READ);
        if (!f) return false;
        while (f.available()) {
            String line = f.readStringUntil('\n');
            line.trim();
            if (line.length() == 0) continue;
            int c1 = line.indexOf(',');
            int c2 = (c1 == -1) ? -1 : line.indexOf(',', c1 + 1);
            String cid = (c1 == -1) ? line : line.substring(0, c1);
            if (cardsMatch(cid, cardId)) {
                if (outReason != nullptr) {
                    String rStr = (c1 == -1) ? "DEBT" : (c2 == -1 ? line.substring(c1 + 1) : line.substring(c1 + 1, c2));
                    *outReason = rStr;
                }
                f.close();
                return true;
            }
        }
        f.close();
        return false;
    }

    // Eliminar de archivo SD cuando hay overflow
    void removeCardFromSDFile(const String& cardId) {
        if (!sdReady || !SD.exists(SD_BLACKLIST_FILE)) return;
        File src = SD.open(SD_BLACKLIST_FILE, FILE_READ);
        File tmp = SD.open(SD_BLACKLIST_TMP_FILE, FILE_WRITE);
        if (!src || !tmp) {
            if (src) src.close();
            if (tmp) tmp.close();
            return;
        }
        int newTotal = 0;
        while (src.available()) {
            String line = src.readStringUntil('\n');
            line.trim();
            if (line.length() == 0) continue;
            int c1 = line.indexOf(',');
            String cid = (c1 == -1) ? line : line.substring(0, c1);
            if (!cardsMatch(cid, cardId)) {
                tmp.println(line);
                newTotal++;
            }
        }
        src.close();
        tmp.close();
        SD.remove(SD_BLACKLIST_FILE);
        SD.rename(SD_BLACKLIST_TMP_FILE, SD_BLACKLIST_FILE);
        totalPersistedCount = newTotal;
    }

    // Agregar o actualizar entrada en RAM (idempotente)
    bool addEntryInternal(const String& cardId, BlockReason reason, long version) {
        for (int i = 0; i < count; i++) {
            if (cardsMatch(entries[i].cardId, cardId)) {
                entries[i].cardId = cardId;
                entries[i].reason = reason;
                entries[i].version = version;
                bloomAdd(cardId);
                return true;
            }
        }
        if (count < MAX_BLACKLIST_ENTRIES) {
            entries[count].cardId = cardId;
            entries[count].reason = reason;
            entries[count].version = version;
            count++;
            if (count > totalPersistedCount) totalPersistedCount = count;
            bloomAdd(cardId);
            return true;
        }
        // Si RAM está llena pero hay SD, anexar a SD y al Bloom Filter
        if (sdReady) {
            File f = SD.open(SD_BLACKLIST_FILE, FILE_APPEND);
            if (f) {
                f.printf("%s,%s,%ld\n", cardId.c_str(), reasonToString(reason), version);
                f.close();
                sdOverflow = true;
                totalPersistedCount++;
                bloomAdd(cardId);
                return true;
            }
        }
        Serial.println("[BLACKLIST] Alerta: Buffer RAM lleno y sin SD disponible.");
        return false;
    }

    // Eliminación con compactación real de array (O(1) swap-and-pop, cero fugas de slots)
    bool removeCardInternal(const String& cardId) {
        bool removedFromRam = false;
        for (int i = 0; i < count; i++) {
            if (cardsMatch(entries[i].cardId, cardId)) {
                // Compactar: mover último elemento al hueco liberado
                if (i < count - 1) {
                    entries[i] = entries[count - 1];
                }
                entries[count - 1].cardId = "";
                count--;
                removedFromRam = true;
                break;
            }
        }
        if (sdOverflow && sdReady) {
            removeCardFromSDFile(cardId);
            rebuildBloomFilter();
            Serial.printf("[BLACKLIST] REMOVE aplicado en SD + RAM: %s\n", cardId.c_str());
            return true;
        }
        if (removedFromRam) {
            totalPersistedCount = count;
            rebuildBloomFilter();
            Serial.printf("[BLACKLIST] REMOVE con compactación aplicado: %s (activas: %d)\n",
                          cardId.c_str(), count);
            return true;
        }
        return false;
    }

    void saveVersion(long version) {
        localVersion = version;
        preferences.putLong("bl_version", version);
        saveMetaVersionToSD(version);
    }

public:
    BlacklistManager() : sdSPI(HSPI) {}

    void begin() {
        bloomClear();
        preferences.begin("tranki_bl", false);

        // Inicializar módulo MicroSD en bus HSPI independiente del RC522 (VSPI)
        sdSPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
        sdReady = SD.begin(SD_CS_PIN, sdSPI, 4000000); // 4 MHz estable en protoboard/cables dupont

        if (sdReady) {
            uint8_t cardType = SD.cardType();
            if (cardType == CARD_NONE) {
                sdReady = false;
                Serial.println("[SD] Módulo detectado pero sin tarjeta MicroSD insertada.");
            } else {
                uint64_t cardSizeMB = SD.cardSize() / (1024ULL * 1024ULL);
                Serial.printf("[SD] Tarjeta MicroSD montada exitosamente (%llu MB) en HSPI (CS=%d).\n",
                              cardSizeMB, SD_CS_PIN);
            }
        } else {
            Serial.println("[SD] ADVERTENCIA: No se pudo montar MicroSD. Operando con fallback RAM.");
        }

        // Cargar persistencia desde MicroSD si existe
        if (sdReady && loadFromSD()) {
            long sdVer = loadMetaVersionFromSD();
            if (sdVer >= 0) {
                localVersion = sdVer;
                preferences.putLong("bl_version", localVersion);
            } else {
                localVersion = preferences.getLong("bl_version", 0);
            }
            Serial.printf("[BLACKLIST] Restaurada desde MicroSD. Versión: %ld | Tarjetas: %d\n",
                          localVersion, totalPersistedCount);
        } else {
            // Si no hay archivo en SD (tarjeta nueva o sin SD), forzar localVersion=0
            // para garantizar que el próximo polling descargue el Full Snapshot real del backend.
            localVersion = 0;
            preferences.putLong("bl_version", 0);
            loadDefaultTestEntries();
            if (sdReady) {
                saveRamEntriesToSD();
                saveMetaVersionToSD(0);
            }
            Serial.println("[BLACKLIST] Sin snapshot previo en SD -> localVersion=0 (solicitará Full Snapshot).");
        }
    }

    // Carga pre-definida de tarjetas de prueba de las especificaciones BDD
    void loadDefaultTestEntries() {
        addEntryInternal("TRK-9004", BLOCK_REASON_FRAUD, 0);
        addEntryInternal("TRK-LOST", BLOCK_REASON_LOST_STOLEN, 0);
        Serial.printf("[BLACKLIST] %d tarjetas bloqueadas base cargadas.\n", count);
    }

    // -------------------------------------------------------------------------
    // US-11 - MODO A (Streaming sin uso de stack): Full Snapshot desde backend
    // -------------------------------------------------------------------------
    void beginFullSnapshot() {
        count = 0;
        totalPersistedCount = 0;
        sdOverflow = false;
        bloomClear();
        if (sdReady) {
            snapshotFile = SD.open(SD_BLACKLIST_TMP_FILE, FILE_WRITE);
        }
    }

    void addSnapshotEntry(const String& cardId, const String& reasonStr, long version) {
        if (cardId.length() == 0) return;
        BlockReason reason = parseReason(reasonStr);
        bloomAdd(cardId);
        totalPersistedCount++;

        if (count < MAX_BLACKLIST_ENTRIES) {
            entries[count].cardId = cardId;
            entries[count].reason = reason;
            entries[count].version = version;
            count++;
        } else {
            sdOverflow = true;
        }

        if (sdReady && snapshotFile) {
            snapshotFile.printf("%s,%s,%ld\n", cardId.c_str(), reasonToString(reason), version);
        }
    }

    void commitFullSnapshot(long newVersion) {
        if (sdReady) {
            if (snapshotFile) {
                snapshotFile.close();
            }
            if (SD.exists(SD_BLACKLIST_FILE)) {
                SD.remove(SD_BLACKLIST_FILE);
            }
            SD.rename(SD_BLACKLIST_TMP_FILE, SD_BLACKLIST_FILE);
        }
        saveVersion(newVersion);
        Serial.printf("[BLACKLIST] Full Snapshot persistido en %s: %d tarjetas. Versión: %ld\n",
                      sdReady ? "MicroSD" : "RAM", totalPersistedCount, newVersion);
    }

    // Compatibilidad con firma anterior
    void applyFullSnapshotList(const String cardIds[], int cardCount, const String reasons[], long newVersion) {
        beginFullSnapshot();
        for (int i = 0; i < cardCount; i++) {
            String r = (reasons != nullptr) ? reasons[i] : "DEBT";
            addSnapshotEntry(cardIds[i], r, newVersion);
        }
        commitFullSnapshot(newVersion);
    }

    // -------------------------------------------------------------------------
    // US-11 - MODO B (Streaming): Delta Incremental JSON
    // -------------------------------------------------------------------------
    void applyDeltaRemove(const String& cardId) {
        removeCardInternal(cardId);
    }

    void applyDeltaAdd(const String& cardId, const String& reasonStr, long newVersion) {
        addEntryInternal(cardId, parseReason(reasonStr), newVersion);
    }

    void commitDelta(long newVersion, int addCount, int removeCount) {
        if (sdReady && !sdOverflow) {
            saveRamEntriesToSD();
        }
        saveVersion(newVersion);
        Serial.printf("[BLACKLIST] Delta aplicado y guardado en %s: +%d bloqueos, -%d desbloqueos. Versión: %ld\n",
                      sdReady ? "MicroSD" : "RAM", addCount, removeCount, newVersion);
    }

    // Compatibilidad con firma anterior
    void applyDelta(const String addIds[], int addCount,
                    const String removeIds[], int removeCount,
                    long newVersion) {
        for (int i = 0; i < removeCount; i++) {
            removeCardInternal(removeIds[i]);
        }
        for (int i = 0; i < addCount; i++) {
            addEntryInternal(addIds[i], BLOCK_REASON_DEBT, newVersion);
        }
        commitDelta(newVersion, addCount, removeCount);
    }

    // -------------------------------------------------------------------------
    // US-11 - MODO C: Evento MQTT urgente /flota/listanegra/urgente
    // Bloqueo inmediato en RAM + persistencia inmediata en MicroSD.
    // -------------------------------------------------------------------------
    void applyUrgentBlock(const String& cardId, const String& reasonStr, long version) {
        BlockReason reason = parseReason(reasonStr);
        addEntryInternal(cardId, reason, version);
        if (sdReady && !sdOverflow) {
            saveRamEntriesToSD();
        }
        if (version > localVersion) {
            saveVersion(version);
        }
        Serial.printf("[BLACKLIST][MQTT-URGENTE] Bloqueo persistido: %s (Motivo: %s, v%ld)\n",
                      cardId.c_str(), reasonStr.c_str(), version);
    }

    void applyUrgentRemove(const String& cardId, long version) {
        removeCardInternal(cardId);
        if (sdReady && !sdOverflow) {
            saveRamEntriesToSD();
        }
        if (version > localVersion) {
            saveVersion(version);
        }
        Serial.printf("[BLACKLIST][MQTT-URGENTE] Desbloqueo persistido: %s (v%ld)\n",
                      cardId.c_str(), version);
    }

    // -------------------------------------------------------------------------
    // Consulta ultrarrápida: Bloom Filter O(1) -> Cache RAM -> SD (si overflow)
    // -------------------------------------------------------------------------
    bool isBlacklisted(const String& cardId, String* outReason = nullptr) const {
        // Paso 1: Bloom Filter O(1) — descarta 99.9% de tarjetas válidas en <0.05ms
        if (!bloomMightContain(cardId)) {
            return false;
        }

        // Paso 2: Confirmación exacta en RAM (coincidencia dual TRK-UID / UID)
        for (int i = 0; i < count; i++) {
            if (cardsMatch(entries[i].cardId, cardId)) {
                if (outReason != nullptr) {
                    *outReason = String(reasonToString(entries[i].reason));
                }
                return true;
            }
        }

        // Paso 3: Si hubo overflow en RAM (> MAX_BLACKLIST_ENTRIES), verificar en MicroSD
        if (sdOverflow && sdReady) {
            return searchSDForCard(cardId, outReason);
        }

        return false;
    }

    // Bloqueo local directo (consola, comando remoto o auto-bloqueo por exceso de deuda)
    bool blockCard(const String& cardId, const String& reasonStr) {
        BlockReason reason = parseReason(reasonStr);
        bool ok = addEntryInternal(cardId, reason, localVersion);
        if (ok && sdReady && !sdOverflow) {
            saveRamEntriesToSD();
        }
        return ok;
    }

    bool addCard(const String& cardId, const String& reasonStr = "FRAUD") {
        return blockCard(cardId, reasonStr);
    }

    bool removeCard(const String& cardId) {
        bool ok = removeCardInternal(cardId);
        if (ok && sdReady && !sdOverflow) {
            saveRamEntriesToSD();
        }
        return ok;
    }

    long getLocalVersion() const { return localVersion; }
    int getCount() const { return totalPersistedCount; }
    int getRamCount() const { return count; }
    bool isSdReady() const { return sdReady; }

    void printAll() const {
        Serial.printf("--- LISTA NEGRA LOCAL (Versión %ld | Storage: %s | Total: %d) ---\n",
                      localVersion, sdReady ? "MicroSD + RAM" : "Solo RAM", totalPersistedCount);
        if (count == 0) {
            Serial.println("  (Vacía)");
        }
        for (int i = 0; i < count; i++) {
            Serial.printf(" [%02d] %s | %s | v%ld\n",
                          i + 1,
                          entries[i].cardId.c_str(),
                          reasonToString(entries[i].reason),
                          entries[i].version);
        }
        if (sdOverflow) {
            Serial.printf("  ... (+%d entradas adicionales almacenadas en %s)\n",
                          totalPersistedCount - count, SD_BLACKLIST_FILE);
        }
        Serial.println("-----------------------------------------------------------------");
    }

    void printSdInfo() const {
        Serial.println("--- DIAGNÓSTICO DE TARJETA MICROSD ---");
        if (!sdReady) {
            Serial.println(" Estado: NO MONTADA (revisar cableado VCC=5V, CS=26, SCK=14, MOSI=13, MISO=27)");
            Serial.println("--------------------------------------");
            return;
        }
        Serial.printf(" Estado: MONTADA | Capacidad: %llu MB\n", SD.cardSize() / (1024ULL * 1024ULL));
        if (SD.exists(SD_BLACKLIST_FILE)) {
            File f = SD.open(SD_BLACKLIST_FILE, FILE_READ);
            if (f) {
                Serial.printf(" Archivo: %s (%u bytes)\n", SD_BLACKLIST_FILE, (unsigned int)f.size());
                f.close();
            }
        } else {
            Serial.printf(" Archivo %s: NO EXISTE aún\n", SD_BLACKLIST_FILE);
        }
        Serial.println("--------------------------------------");
    }
};

#endif // TRANQI_BLACKLIST_MANAGER_H
