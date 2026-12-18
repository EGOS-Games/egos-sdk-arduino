# EGOS SDK for Arduino

An Arduino library for building EGOS hardware modules. Works with ESP32, ESP8266, Arduino + Ethernet Shield, and any Arduino-compatible board with network connectivity.

## Quick Start

```cpp
#include <WiFi.h>
#include <EgosSDK.h>

WiFiClient wifiClient;
EgosModule egos(wifiClient, "my-module-001");

void handleCommand(const char *deviceId, const char *command, JsonObject params) {
    if (strcmp(deviceId, "led1") == 0 && strcmp(command, "setState") == 0) {
        const char *state = params["state"] | "off";
        digitalWrite(LED_PIN, strcmp(state, "on") == 0 ? HIGH : LOW);
    }
}

void setup() {
    WiFi.begin("egos", "egosegos");
    while (WiFi.status() != WL_CONNECTED) delay(500);

    egos.addDevice("button1", "button", "Button 1");
    egos.addDevice("led1", "led", "Status LED");
    egos.onOutputCommand(handleCommand);
    egos.begin();
}

void loop() {
    egos.loop();
    // your hardware logic here...
    egos.publishInput("button1", "changed", "{\"pressed\":true}");
}
```

## Installation

### Arduino IDE

1. Download this repository as a ZIP
2. Sketch > Include Library > Add .ZIP Library
3. Install dependencies: PubSubClient, ArduinoJson (via Library Manager)

### PlatformIO

```ini
[env:esp32]
platform = espressif32
board = esp32dev
lib_deps =
    https://github.com/EGOS-Games/egos-sdk-arduino.git
    knolleary/PubSubClient
    bblanchon/ArduinoJson
```

### Manual

Clone into your Arduino libraries folder:
```bash
cd ~/Arduino/libraries
git clone https://github.com/EGOS-Games/egos-sdk-arduino.git EgosSDK
```

## Dependencies

- [PubSubClient](https://github.com/knolleary/pubsubclient) — MQTT client
- [ArduinoJson](https://github.com/bblanchon/ArduinoJson) — JSON parsing/building

## Supported Boards

| Board | Network | Client Class |
|-------|---------|-------------|
| ESP32 | WiFi | `WiFiClient` |
| ESP8266 | WiFi | `WiFiClient` |
| Arduino Uno/Mega + Ethernet Shield | Ethernet | `EthernetClient` |
| Arduino MKR WiFi 1010 | WiFi | `WiFiClient` |
| Any board + W5500 | Ethernet | `EthernetClient` |

## API Reference

### Constructor

```cpp
EgosModule(Client &networkClient, const char *moduleId);
```
Create a module with any Arduino `Client` (WiFiClient, EthernetClient, etc.) and a unique module ID.

### Configuration

```cpp
void setBroker(const char *host, uint16_t port = 1883);
void setKeepalive(uint16_t seconds);  // default: 15
```

### Adding Devices

```cpp
bool addDevice(const char *id, const char *type, const char *name,
               const char *configJson = nullptr);
```
Add before calling `begin()`. Returns false if max devices (16) reached.

### Callbacks

```cpp
void onOutputCommand(EgosCommandCallback cb);
// cb signature: void(const char *deviceId, const char *command, JsonObject params)

void onConfiguration(EgosConfigCallback cb);
// cb signature: void(const char *deviceId, JsonObject config)

void onConnected(EgosEventCallback cb);
void onDisconnected(EgosEventCallback cb);
// cb signature: void()
```

### Lifecycle

```cpp
void begin();   // Call in setup() after network is connected
void loop();    // Call in loop() — handles MQTT + auto-reconnect
```

### Publishing

```cpp
bool publishInput(const char *deviceId, const char *command,
                  const char *paramsJson = "{}");
bool publishState(const char *deviceId, const char *stateJson);
```
Returns false if not connected.

### Status

```cpp
const char *getModuleId() const;
bool isConnected() const;
```

## Connection Behavior

- **Auto-reconnect** with exponential backoff (1s to 30s)
- **Device registration** automatic on every MQTT connect
- **Last will** — broker notifies controller on ungraceful disconnect
- **Credential provisioning** — received via MQTT, logged to Serial (override for your platform)

## MQTT Topics

| Direction | Topic | QoS | Payload |
|-----------|-------|-----|---------|
| Publish | `module/register` | 1 | Device array JSON |
| Publish | `{moduleId}/device/{deviceId}/input` | 0 | `{"command":"...","parameters":{...}}` |
| Publish | `{moduleId}/device/{deviceId}/state` | 0 | State JSON |
| Subscribe | `{moduleId}/device/+/output` | 1 | `{"command":"...","parameters":{...}}` |
| Subscribe | `{moduleId}/device/+/configuration/set` | 1 | Config JSON |
| Subscribe | `{moduleId}/credentials/set` | 1 | `{"ssid":"...","password":"..."}` |
| Subscribe | `{moduleId}/credentials/reset` | 1 | (empty) |
| Last Will | `client/disconnect` | 1 | `{"id":"...","status":"disconnected"}` |

## Example

See `examples/BasicButtons/BasicButtons.ino` for a complete example with 4 buttons and an LED.

## EGOS Module Protocol Guide (Build Without the SDK)

You don't need this SDK to build an EGOS module. Any device that speaks MQTT can be a module — Arduino, Raspberry Pi, Python script, Node.js app, or anything else. Here's the complete protocol.

### 1. Connect to the MQTT Broker

The EGOS controller runs an MQTT broker (Aedes). Connect to it on port **1883**. On the default EGOS network, the broker is the gateway (the Raspberry Pi running the controller). On other networks, the broker is discoverable via mDNS at `egos.local`.

**Your MQTT client ID must be your module ID.** The controller identifies modules by client ID.

### 2. Generate a Module ID

Your module ID must be unique. The convention is `{type}-{identifier}`, e.g.:
- `my-buttons-001`
- `sensor-module-AABBCCDDEEFF` (using MAC address)
- `custom-puzzle-room3`

### 3. Set a Last Will

Configure your MQTT client's Last Will and Testament so the controller detects disconnections:

- **Topic:** `client/disconnect`
- **Payload:** `{"id":"your-module-id","status":"disconnected"}`
- **QoS:** 1
- **Retain:** false

### 4. Register Your Devices

On connect, publish a JSON array of your devices:

- **Topic:** `module/register`
- **QoS:** 1
- **Payload:**

```json
[
  {
    "id": "button1",
    "type": "button",
    "name": "Button 1"
  },
  {
    "id": "led1",
    "type": "led",
    "name": "Status LED",
    "configuration": {
      "color": "red"
    }
  }
]
```

Each device needs:
- `id` — unique within your module (used in topic paths)
- `type` — device type: `button`, `sensor`, `led`, `motor`, `neopixel`, `keypad`, `lcd`, `switch`, `dmx`, `speaker`, `camera`, etc.
- `name` — human-readable name shown in EGOS Studio
- `configuration` — (optional) device-specific config object

### 5. Subscribe to Command Topics

```
{moduleId}/device/+/output                 — Output commands (QoS 1)
{moduleId}/device/+/configuration/set      — Configuration updates (QoS 1)
{moduleId}/credentials/set                 — WiFi credential provisioning (QoS 1)
{moduleId}/credentials/reset               — Reset credentials (QoS 1)
```

### 6. Handle Output Commands

Messages on `{moduleId}/device/{deviceId}/output`:

```json
{"command": "setState", "parameters": {"state": "on"}}
```

| Device Type | Commands |
|-------------|----------|
| `led` | `setState` (state: "on"/"off") |
| `motor` | `forward`, `reverse`, `stop` (speed, duration) |
| `neopixel` | `setColor` (pixel, red, green, blue) |
| `lcd` | `write` (line, char, text), `clear` |
| `dmx` | `setChannel`, `setChannels`, `blackout`, `restore` |

### 7. Publish Input Events

Topic: `{moduleId}/device/{deviceId}/input` (QoS 0)

```json
{"command": "changed", "parameters": {"pressed": true}}
{"command": "reading", "parameters": {"temperature": 23.5}}
{"command": "keyPress", "parameters": {"key": "5"}}
```

### 8. Publish State Updates (Optional)

Topic: `{moduleId}/device/{deviceId}/state` (QoS 0) — device state as JSON.

### 9. Handle Credential Provisioning (Optional)

- **Set:** `{"ssid":"MyWiFi","password":"MyPassword"}` on `{moduleId}/credentials/set`
- **Reset:** empty message on `{moduleId}/credentials/reset`

### Complete Topic Reference

| Direction | Topic | QoS | Payload |
|-----------|-------|-----|---------|
| Publish | `module/register` | 1 | Device array JSON |
| Publish | `{moduleId}/device/{deviceId}/input` | 0 | `{"command":"...","parameters":{...}}` |
| Publish | `{moduleId}/device/{deviceId}/state` | 0 | State JSON |
| Subscribe | `{moduleId}/device/+/output` | 1 | `{"command":"...","parameters":{...}}` |
| Subscribe | `{moduleId}/device/+/configuration/set` | 1 | Config JSON |
| Subscribe | `{moduleId}/credentials/set` | 1 | `{"ssid":"...","password":"..."}` |
| Subscribe | `{moduleId}/credentials/reset` | 1 | (empty) |
| Last Will | `client/disconnect` | 1 | `{"id":"...","status":"disconnected"}` |

### Minimal Arduino Example

```cpp
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

const char *MODULE_ID = "my-arduino-001";
WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

void onConnect() {
    // Register devices
    mqtt.publish("module/register",
        "[{\"id\":\"sensor1\",\"type\":\"sensor\",\"name\":\"Temperature\"}]", true);
    // Subscribe to commands
    char topic[64];
    snprintf(topic, sizeof(topic), "%s/device/+/output", MODULE_ID);
    mqtt.subscribe(topic, 1);
}

void setup() {
    WiFi.begin("egos", "egosegos");
    while (WiFi.status() != WL_CONNECTED) delay(500);

    mqtt.setServer("egos.local", 1883);
    char lwt[128];
    snprintf(lwt, sizeof(lwt), "{\"id\":\"%s\",\"status\":\"disconnected\"}", MODULE_ID);
    mqtt.connect(MODULE_ID, nullptr, nullptr, "client/disconnect", 1, false, lwt);
    onConnect();
}

void loop() {
    mqtt.loop();
    // Publish a reading
    char payload[128];
    snprintf(payload, sizeof(payload),
        "{\"command\":\"reading\",\"parameters\":{\"temperature\":%.1f}}", 22.5);
    char topic[64];
    snprintf(topic, sizeof(topic), "%s/device/sensor1/input", MODULE_ID);
    mqtt.publish(topic, payload);
    delay(5000);
}
```
