/**
 * EGOS SDK Example — Basic Buttons
 *
 * Demonstrates a simple EGOS module with 4 buttons and 1 LED.
 * Buttons publish press/release events. The LED is controlled
 * via output commands from the EGOS controller.
 *
 * Works with:
 *   - ESP32 (WiFi)
 *   - ESP8266 (WiFi)
 *   - Arduino + Ethernet Shield (swap WiFiClient for EthernetClient)
 *
 * Dependencies:
 *   - EgosSDK
 *   - PubSubClient
 *   - ArduinoJson
 */

// --- Choose your network ---
// For ESP32/ESP8266:
#include <WiFi.h>
// For Arduino + Ethernet Shield, use instead:
// #include <Ethernet.h>

#include <EgosSDK.h>

// --------------------------------------------------------------------------
// Configuration
// --------------------------------------------------------------------------

const char *WIFI_SSID = "egos";
const char *WIFI_PASS = "egosegos";

// Use a unique ID for your module
const char *MODULE_ID = "basic-buttons-001";

// Button and LED pins
const int BUTTON_PINS[] = {4, 5, 6, 7};
const int NUM_BUTTONS = 4;
const int LED_PIN = 8;

// Debounce
const unsigned long DEBOUNCE_MS = 50;
bool buttonStates[4] = {false};
unsigned long lastDebounce[4] = {0};

// --------------------------------------------------------------------------
// Network & Module Setup
// --------------------------------------------------------------------------

// For ESP32/ESP8266:
WiFiClient wifiClient;
// For Arduino + Ethernet:
// EthernetClient ethClient;

EgosModule egos(wifiClient, MODULE_ID);
// EgosModule egos(ethClient, MODULE_ID);

// --------------------------------------------------------------------------
// Command Handler
// --------------------------------------------------------------------------

void handleCommand(const char *deviceId, const char *command, JsonObject params) {
    Serial.print("Command: device=");
    Serial.print(deviceId);
    Serial.print(", command=");
    Serial.println(command);

    if (strcmp(deviceId, "led1") == 0 && strcmp(command, "setState") == 0) {
        const char *state = params["state"] | "off";
        digitalWrite(LED_PIN, strcmp(state, "on") == 0 ? HIGH : LOW);
        Serial.println(strcmp(state, "on") == 0 ? "LED ON" : "LED OFF");
    }
}

void handleConnected() {
    Serial.print("Connected to EGOS! Module ID: ");
    Serial.println(egos.getModuleId());
}

// --------------------------------------------------------------------------
// Setup
// --------------------------------------------------------------------------

void setup() {
    Serial.begin(115200);
    Serial.println("EGOS Basic Buttons Example");

    // Setup GPIO
    for (int i = 0; i < NUM_BUTTONS; i++) {
        pinMode(BUTTON_PINS[i], INPUT_PULLUP);
    }
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);

    // Connect to WiFi
    Serial.print("Connecting to WiFi...");
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.println(" connected!");
    Serial.print("IP: ");
    Serial.println(WiFi.localIP());

    // For Ethernet instead:
    // byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED};
    // Ethernet.begin(mac);

    // Configure EGOS module
    egos.addDevice("button1", "button", "Button 1");
    egos.addDevice("button2", "button", "Button 2");
    egos.addDevice("button3", "button", "Button 3");
    egos.addDevice("button4", "button", "Button 4");
    egos.addDevice("led1", "led", "Status LED");

    egos.onOutputCommand(handleCommand);
    egos.onConnected(handleConnected);

    // Set broker (defaults to egos.local:1883)
    // egos.setBroker("192.168.1.100", 1883);

    egos.begin();
}

// --------------------------------------------------------------------------
// Loop
// --------------------------------------------------------------------------

void loop() {
    egos.loop();

    // Scan buttons
    for (int i = 0; i < NUM_BUTTONS; i++) {
        bool pressed = (digitalRead(BUTTON_PINS[i]) == LOW); // Active low

        if (pressed != buttonStates[i]) {
            if (millis() - lastDebounce[i] >= DEBOUNCE_MS) {
                buttonStates[i] = pressed;
                lastDebounce[i] = millis();

                // Build device ID
                char deviceId[16];
                snprintf(deviceId, sizeof(deviceId), "button%d", i + 1);

                // Publish event
                char params[32];
                snprintf(params, sizeof(params), "{\"pressed\":%s}",
                         pressed ? "true" : "false");
                egos.publishInput(deviceId, "changed", params);

                Serial.print(deviceId);
                Serial.println(pressed ? " PRESSED" : " RELEASED");
            }
        } else {
            lastDebounce[i] = millis();
        }
    }
}
