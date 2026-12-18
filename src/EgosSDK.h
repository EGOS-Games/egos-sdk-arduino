/**
 * @file EgosSDK.h
 * @brief EGOS SDK for Arduino — single-header library
 *
 * Provides MQTT connectivity, device registration, and the EGOS
 * module protocol for building hardware modules on any Arduino-compatible
 * board with network connectivity.
 *
 * Dependencies:
 *   - PubSubClient (MQTT)
 *   - ArduinoJson (JSON parsing/building)
 *   - A network Client (WiFiClient, EthernetClient, etc.)
 *
 * Usage:
 *   1. Define devices with EgosDevice structs
 *   2. Create an EgosModule with your network Client
 *   3. Call begin() in setup()
 *   4. Call loop() in loop()
 *   5. Publish input events with publishInput()
 */

#ifndef EGOS_SDK_H
#define EGOS_SDK_H

#include <Arduino.h>
#include <Client.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

/** Maximum number of devices per module */
#ifndef EGOS_MAX_DEVICES
#define EGOS_MAX_DEVICES 16
#endif

/** Maximum topic/payload buffer sizes */
#ifndef EGOS_TOPIC_BUF_SIZE
#define EGOS_TOPIC_BUF_SIZE 128
#endif

#ifndef EGOS_PAYLOAD_BUF_SIZE
#define EGOS_PAYLOAD_BUF_SIZE 512
#endif

/**
 * Device definition for registration with the EGOS controller.
 */
struct EgosDevice {
    const char *id;             /**< Unique device ID (e.g., "button1") */
    const char *type;           /**< Device type (e.g., "button", "sensor", "led") */
    const char *name;           /**< Human-readable name */
    const char *configJson;     /**< Optional JSON config string, or NULL */
};

/**
 * Callback for output commands from the controller.
 *
 * @param deviceId  Target device ID
 * @param command   Command name (e.g., "setState")
 * @param params    Parsed JSON parameters (may be null)
 */
typedef void (*EgosCommandCallback)(const char *deviceId, const char *command,
                                     JsonObject params);

/**
 * Callback for configuration updates from the controller.
 *
 * @param deviceId  Target device ID
 * @param config    Parsed JSON configuration
 */
typedef void (*EgosConfigCallback)(const char *deviceId, JsonObject config);

/** Callback for connection/disconnection events. */
typedef void (*EgosEventCallback)();

/**
 * EGOS Module — main SDK class.
 *
 * Wraps PubSubClient with the EGOS protocol: automatic device registration,
 * topic management, credential provisioning, and reconnection.
 */
class EgosModule {
public:
    /**
     * Construct an EGOS module.
     *
     * @param networkClient  Reference to a network Client (WiFiClient, EthernetClient, etc.)
     * @param moduleId       Unique module ID string
     */
    EgosModule(Client &networkClient, const char *moduleId)
        : _mqtt(networkClient)
        , _moduleId(moduleId)
        , _brokerHost("egos.local")
        , _brokerPort(1883)
        , _deviceCount(0)
        , _onCommand(nullptr)
        , _onConfig(nullptr)
        , _onConnected(nullptr)
        , _onDisconnected(nullptr)
        , _connected(false)
        , _lastReconnectAttempt(0)
        , _reconnectDelay(1000)
        , _keepalive(15)
    {
        _mqtt.setBufferSize(EGOS_PAYLOAD_BUF_SIZE);
    }

    /** Set the MQTT broker address. Default: "egos.local" port 1883. */
    void setBroker(const char *host, uint16_t port = 1883) {
        _brokerHost = host;
        _brokerPort = port;
    }

    /** Set MQTT keepalive interval in seconds. Default: 15. */
    void setKeepalive(uint16_t seconds) {
        _keepalive = seconds;
        _mqtt.setKeepAlive(seconds);
    }

    /**
     * Add a device to the module. Must be called before begin().
     *
     * @param id         Device ID
     * @param type       Device type
     * @param name       Human-readable name
     * @param configJson Optional JSON config string, or NULL
     * @return true if added, false if max devices reached
     */
    bool addDevice(const char *id, const char *type, const char *name,
                   const char *configJson = nullptr) {
        if (_deviceCount >= EGOS_MAX_DEVICES) return false;
        _devices[_deviceCount] = {id, type, name, configJson};
        _deviceCount++;
        return true;
    }

    /** Set output command callback. */
    void onOutputCommand(EgosCommandCallback cb) { _onCommand = cb; }

    /** Set configuration update callback. */
    void onConfiguration(EgosConfigCallback cb) { _onConfig = cb; }

    /** Set connected callback. */
    void onConnected(EgosEventCallback cb) { _onConnected = cb; }

    /** Set disconnected callback. */
    void onDisconnected(EgosEventCallback cb) { _onDisconnected = cb; }

    /** Get the module ID. */
    const char *getModuleId() const { return _moduleId; }

    /** Check if connected to the MQTT broker. */
    bool isConnected() const { return _connected; }

    /**
     * Initialize the module. Call in setup() after network is connected.
     */
    void begin() {
        _mqtt.setServer(_brokerHost, _brokerPort);
        _mqtt.setKeepAlive(_keepalive);
        _mqtt.setCallback([this](char *topic, byte *payload, unsigned int length) {
            _handleMessage(topic, payload, length);
        });
        _connect();
    }

    /**
     * Process MQTT messages and maintain connection. Call in loop().
     */
    void loop() {
        if (!_mqtt.connected()) {
            if (_connected) {
                _connected = false;
                if (_onDisconnected) _onDisconnected();
            }

            unsigned long now = millis();
            if (now - _lastReconnectAttempt >= _reconnectDelay) {
                _lastReconnectAttempt = now;
                _connect();
                // Exponential backoff, cap at 30s
                if (!_connected) {
                    _reconnectDelay = min(_reconnectDelay * 2, (unsigned long)30000);
                }
            }
        } else {
            _mqtt.loop();
        }
    }

    /**
     * Publish an input event from a device.
     *
     * @param deviceId   Device ID (e.g., "button1")
     * @param command    Command name (e.g., "changed")
     * @param paramsJson JSON string for parameters (e.g., "{\"pressed\":true}")
     * @return true if published
     */
    bool publishInput(const char *deviceId, const char *command,
                      const char *paramsJson = "{}") {
        if (!_connected) return false;

        char topic[EGOS_TOPIC_BUF_SIZE];
        snprintf(topic, sizeof(topic), "%s/device/%s/input", _moduleId, deviceId);

        JsonDocument doc;
        doc["command"] = command;
        doc["parameters"] = serialized(paramsJson);

        char payload[EGOS_PAYLOAD_BUF_SIZE];
        serializeJson(doc, payload, sizeof(payload));

        return _mqtt.publish(topic, payload);
    }

    /**
     * Publish a state update for a device.
     *
     * @param deviceId  Device ID
     * @param stateJson JSON string for device state
     * @return true if published
     */
    bool publishState(const char *deviceId, const char *stateJson) {
        if (!_connected) return false;

        char topic[EGOS_TOPIC_BUF_SIZE];
        snprintf(topic, sizeof(topic), "%s/device/%s/state", _moduleId, deviceId);

        return _mqtt.publish(topic, stateJson);
    }

private:
    PubSubClient _mqtt;
    const char *_moduleId;
    const char *_brokerHost;
    uint16_t _brokerPort;

    EgosDevice _devices[EGOS_MAX_DEVICES];
    uint8_t _deviceCount;

    EgosCommandCallback _onCommand;
    EgosConfigCallback _onConfig;
    EgosEventCallback _onConnected;
    EgosEventCallback _onDisconnected;

    bool _connected;
    unsigned long _lastReconnectAttempt;
    unsigned long _reconnectDelay;
    uint16_t _keepalive;

    void _connect() {
        // Build last will payload
        char lwt[128];
        snprintf(lwt, sizeof(lwt), "{\"id\":\"%s\",\"status\":\"disconnected\"}", _moduleId);

        if (_mqtt.connect(_moduleId, nullptr, nullptr, "client/disconnect", 1, false, lwt)) {
            _connected = true;
            _reconnectDelay = 1000;

            _registerDevices();
            _subscribeTopics();

            if (_onConnected) _onConnected();
        }
    }

    void _registerDevices() {
        JsonDocument doc;
        JsonArray arr = doc.to<JsonArray>();

        for (uint8_t i = 0; i < _deviceCount; i++) {
            JsonObject obj = arr.add<JsonObject>();
            obj["id"] = _devices[i].id;
            obj["type"] = _devices[i].type;
            obj["name"] = _devices[i].name;
            if (_devices[i].configJson) {
                obj["configuration"] = serialized(_devices[i].configJson);
            }
        }

        char payload[EGOS_PAYLOAD_BUF_SIZE];
        serializeJson(doc, payload, sizeof(payload));
        _mqtt.publish("module/register", payload, true);
    }

    void _subscribeTopics() {
        char topic[EGOS_TOPIC_BUF_SIZE];

        snprintf(topic, sizeof(topic), "%s/device/+/output", _moduleId);
        _mqtt.subscribe(topic, 1);

        snprintf(topic, sizeof(topic), "%s/device/+/configuration/set", _moduleId);
        _mqtt.subscribe(topic, 1);

        snprintf(topic, sizeof(topic), "%s/credentials/set", _moduleId);
        _mqtt.subscribe(topic, 1);

        snprintf(topic, sizeof(topic), "%s/credentials/reset", _moduleId);
        _mqtt.subscribe(topic, 1);
    }

    void _handleMessage(char *topic, byte *payload, unsigned int length) {
        // Null-terminate payload
        char data[EGOS_PAYLOAD_BUF_SIZE];
        unsigned int copyLen = min(length, (unsigned int)(sizeof(data) - 1));
        memcpy(data, payload, copyLen);
        data[copyLen] = '\0';

        String topicStr(topic);

        if (topicStr.endsWith("/credentials/set")) {
            _handleCredentialsSet(data);
        } else if (topicStr.endsWith("/credentials/reset")) {
            _handleCredentialsReset();
        } else if (topicStr.endsWith("/configuration/set")) {
            _handleConfiguration(topic, data);
        } else if (topicStr.endsWith("/output")) {
            _handleOutputCommand(topic, data);
        }
    }

    void _handleOutputCommand(const char *topic, const char *data) {
        if (!_onCommand) return;

        char deviceId[32];
        if (!_extractDeviceId(topic, deviceId, sizeof(deviceId))) return;

        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, data);
        if (err) return;

        const char *command = doc["command"] | "";
        JsonObject params = doc["parameters"];
        _onCommand(deviceId, command, params);
    }

    void _handleConfiguration(const char *topic, const char *data) {
        if (!_onConfig) return;

        char deviceId[32];
        if (!_extractDeviceId(topic, deviceId, sizeof(deviceId))) return;

        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, data);
        if (err) return;

        JsonObject config = doc.as<JsonObject>();
        _onConfig(deviceId, config);
    }

    void _handleCredentialsSet(const char *data) {
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, data);
        if (err) return;

        const char *ssid = doc["ssid"];
        const char *password = doc["password"];
        if (!ssid || !password) return;

        // Store credentials — platform-specific
        // On ESP32/ESP8266, you could save to EEPROM/Preferences and restart
        // On Arduino, log and let the user handle it
        Serial.print("[egos] New WiFi credentials received - SSID: ");
        Serial.println(ssid);
        Serial.println("[egos] Override _handleCredentialsSet() for your platform");
    }

    void _handleCredentialsReset() {
        Serial.println("[egos] WiFi credentials reset requested");
        Serial.println("[egos] Override _handleCredentialsReset() for your platform");
    }

    bool _extractDeviceId(const char *topic, char *deviceId, size_t bufSize) {
        const char *deviceMarker = strstr(topic, "/device/");
        if (!deviceMarker) return false;

        const char *start = deviceMarker + 8;
        const char *end = strchr(start, '/');
        if (!end) return false;

        size_t len = end - start;
        if (len == 0 || len >= bufSize) return false;

        memcpy(deviceId, start, len);
        deviceId[len] = '\0';
        return true;
    }
};

#endif /* EGOS_SDK_H */
