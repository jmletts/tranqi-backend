package com.tranki.backend.blacklist.adapter.out.messaging;

import com.fasterxml.jackson.databind.ObjectMapper;
import com.fasterxml.jackson.databind.node.ObjectNode;
import com.tranki.backend.blacklist.application.port.out.BlacklistEventPublisherPort;
import com.tranki.backend.blacklist.domain.BlacklistEntry;
import jakarta.annotation.PostConstruct;
import jakarta.annotation.PreDestroy;
import org.eclipse.paho.client.mqttv3.MqttClient;
import org.eclipse.paho.client.mqttv3.MqttConnectOptions;
import org.eclipse.paho.client.mqttv3.MqttMessage;
import org.eclipse.paho.client.mqttv3.persist.MemoryPersistence;
import org.springframework.beans.factory.annotation.Value;
import org.springframework.stereotype.Component;

import java.math.BigDecimal;
import java.nio.charset.StandardCharsets;

@Component
public class MqttBlacklistEventPublisher implements BlacklistEventPublisherPort {

    private static final String VALIDATOR_COMMANDS_TOPIC = "/flota/validadores/commands";

    private final ObjectMapper objectMapper;

    @Value("${mqtt.broker.host:localhost}")
    private String mqttHost;

    @Value("${mqtt.broker.port:1883}")
    private int mqttPort;

    @Value("${mqtt.client.id:tranki-backend-node}")
    private String clientId;

    @Value("${mqtt.topics.blacklist-urgent:/flota/listanegra/urgente}")
    private String urgentTopic;

    private MqttClient mqttClient;
    private MqttConnectOptions connectOptions;

    public MqttBlacklistEventPublisher(ObjectMapper objectMapper) {
        this.objectMapper = objectMapper;
    }

    @PostConstruct
    public void init() {
        String brokerUrl = "tcp://" + mqttHost + ":" + mqttPort;
        connectOptions = new MqttConnectOptions();
        connectOptions.setAutomaticReconnect(true);
        connectOptions.setCleanSession(true);
        connectOptions.setConnectionTimeout(5);

        try {
            mqttClient = new MqttClient(brokerUrl, clientId + "-" + ProcessHandle.current().pid(), new MemoryPersistence());
            mqttClient.connect(connectOptions);
            System.out.println("[MQTT] Conectado exitosamente al broker: " + brokerUrl);
        } catch (Exception e) {
            System.err.println("[MQTT WARN] Broker no disponible al iniciar (" + brokerUrl + "): " + e.getMessage());
        }
    }

    @PreDestroy
    public void destroy() {
        try {
            if (mqttClient != null && mqttClient.isConnected()) {
                mqttClient.disconnect();
            }
            if (mqttClient != null) {
                mqttClient.close();
            }
        } catch (Exception ignored) {
        }
    }

    @Override
    public void publishUrgentBlock(BlacklistEntry entry) {
        try {
            ObjectNode json = objectMapper.createObjectNode();
            json.put("action", entry.isActive() ? "BLOCK" : "REMOVE");
            json.put("cardId", entry.getCardId());
            if (entry.isActive() && entry.getReason() != null) {
                json.put("reason", entry.getReason().name());
            }
            json.put("version", entry.getVersion());

            publishToTopic(urgentTopic, objectMapper.writeValueAsString(json));
        } catch (Exception e) {
            System.err.println("[MQTT ERROR] No se pudo publicar el evento en MQTT: " + e.getMessage());
        }
    }

    @Override
    public void publishUrgentUnblock(String cardId, long newVersion) {
        try {
            ObjectNode json = objectMapper.createObjectNode();
            json.put("action", "REMOVE");
            json.put("cardId", cardId);
            json.put("version", newVersion);

            publishToTopic(urgentTopic, objectMapper.writeValueAsString(json));
        } catch (Exception e) {
            System.err.println("[MQTT ERROR] No se pudo publicar el desbloqueo en MQTT: " + e.getMessage());
        }
    }

    @Override
    public void publishCardBalanceSync(String cardId, BigDecimal balance) {
        try {
            ObjectNode json = objectMapper.createObjectNode();
            json.put("action", "SET_BALANCE");
            json.put("cardId", cardId);
            json.put("balance", balance.doubleValue());

            publishToTopic(VALIDATOR_COMMANDS_TOPIC, objectMapper.writeValueAsString(json));
        } catch (Exception e) {
            System.err.println("[MQTT ERROR] No se pudo publicar SET_BALANCE en MQTT: " + e.getMessage());
        }
    }

    private synchronized void publishToTopic(String topic, String payload) throws Exception {
        if (mqttClient == null) {
            String brokerUrl = "tcp://" + mqttHost + ":" + mqttPort;
            mqttClient = new MqttClient(brokerUrl, clientId + "-" + ProcessHandle.current().pid(), new MemoryPersistence());
        }
        if (!mqttClient.isConnected()) {
            mqttClient.connect(connectOptions);
        }
        MqttMessage msg = new MqttMessage(payload.getBytes(StandardCharsets.UTF_8));
        msg.setQos(1);
        mqttClient.publish(topic, msg);
        System.out.println("[MQTT] Published to " + topic + ": " + payload);
    }
}
