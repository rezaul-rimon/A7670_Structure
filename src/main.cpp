#include <config.h>

//Function prototypes
void networkTask(void *param); 
void mainTask(void *param);
void mqttCallback(char* topic, byte* payload, unsigned int length);
bool connectGSM();
void reconnectMqtt();

//FreeRTOS Tasks and instance
QueueHandle_t mqttQueue;
SemaphoreHandle_t modemMutex;
TaskHandle_t networkTaskHandle;
TaskHandle_t mainTaskHandle;

//Objects for GSM, MQTT, and ESP-NOW
TinyGsm modem(SerialAT);
TinyGsmClient gsmClient(modem);
PubSubClient mqtt(gsmClient);

//=============Start of the code============
// Function to connect to GSM network
bool connectGSM() {
  Serial.println("[GSM] Initializing modem...");
  modem.restart();
  vTaskDelay(pdMS_TO_TICKS(3000)); // Adjust delay as needed
  
  if (modem.getSimStatus() != SIM_READY) return false;
  Serial.println("[GSM] Connecting to network...");
  if (!modem.waitForNetwork()) return false;
  if (!modem.gprsConnect(apn)) return false;
  Serial.println("[GSM] Connected to GPRS!");
  return true;
}

// Function to reconnect to MQTT broker
void reconnectMqtt() {
  if (!mqtt.connected() && gsmConnected) {
    leds[0]=CRGB::Orange; 
    FastLED.show();
    char clientId[32];
    snprintf(clientId, sizeof(clientId), "A7670E_%04X%04X", random(0xffff), random(0xffff));
    Serial.print("[MQTT] Connecting as client ID: ");
    Serial.println(clientId);

    if (mqtt.connect(clientId, mqttUser, mqttPass)) {
      Serial.println("[MQTT] Connected");
      leds[0]=CRGB::Black; 
      FastLED.show();
      snprintf(mqttSubTopic, sizeof(mqttSubTopic), "%s/%s", MQTT_SUB, DEVICE_ID);
      mqtt.subscribe(mqttSubTopic);
      Serial.print("[MQTT] Subscribed to topic: ");
      Serial.println(mqttSubTopic);
    } else {
      Serial.print("[MQTT] Failed, rc=");
      Serial.println(mqtt.state());
    }
  }
}

// Callback function for MQTT messages
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  leds[0]=CRGB::Blue; 
  FastLED.show();
  vTaskDelay(pdMS_TO_TICKS(100));
  leds[0]=CRGB::Black;
  FastLED.show();

  String message;
  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  Serial.println("[MQTT IN] Topic: " + String(topic));
  Serial.println("[MQTT IN] Message: " + message);

  /*
  message.trim();           // Removes leading/trailing whitespace
  message.replace(" ", ""); // Removes all internal spaces
  Serial.println("📥 Message: " + message);
  */

  // You can add command handling here if needed

}

// Function to power cycle the GSM module
void powerCycleGSM() {
  Serial.println("🔁 Power cycling GSM module...");
  digitalWrite(MODEM_PWR, LOW);   // Turn off GSM
  leds[0]=CRGB::Red; 
  FastLED.show();
  delay(2000);                    // Wait 2 seconds
  digitalWrite(MODEM_PWR, HIGH);  // Turn on GSM
  leds[0]=CRGB::Orange; 
  FastLED.show();
  delay(3000);
  leds[0]=CRGB::Black; 
  FastLED.show();                    // Wait 3 seconds for boot
}

// Setup function to initialize everything
void networkTask(void *param) {
  Serial.println("Network Task Started...");
  enum GsmState { GSM_INIT, GSM_CONNECTING, GSM_CONNECTED, GSM_ERROR };
  GsmState gsmState = GSM_INIT;
  // bool gsmConnected = false;

  for (;;) {
    if (xSemaphoreTake(modemMutex, pdMS_TO_TICKS(200))) {
      mqtt.loop();

      switch (gsmState) {
        case GSM_INIT:
          Serial.println("[GSM] Restarting modem...");
          leds[0]=CRGB::Red; 
          FastLED.show();
          modem.restart();
          delay(2000);
          gsmState = GSM_CONNECTING;
          break;

        case GSM_CONNECTING:
          Serial.println("[GSM] Checking SIM and Network...");
          if (modem.getSimStatus() == SIM_READY && modem.waitForNetwork()) {
            if (modem.gprsConnect(apn)) {
              Serial.println("[GSM] Connected to GPRS");
              gsmConnected = true;
              gsmState = GSM_CONNECTED;
            } else {
              Serial.println("❌ Failed to connect GPRS");
              gsmState = GSM_ERROR;
            }
          } else {
            Serial.println("❌ SIM or Network not ready");
            gsmState = GSM_ERROR;
          }
          break;

        case GSM_CONNECTED:
          if (!modem.isGprsConnected()) {
            Serial.println("❌ Lost GPRS connection");
            gsmConnected = false;
            gsmState = GSM_ERROR;
          } else if (!mqtt.connected()) {
            reconnectMqtt();
          }
          break;

        case GSM_ERROR:
          Serial.println("[GSM] GSM Error. Power cycling...");
          gsmConnected = false;

          // 🔁 Try hardware reset
          powerCycleGSM();

          vTaskDelay(pdMS_TO_TICKS(2000));
          gsmState = GSM_INIT;
          break;
      }

      xSemaphoreGive(modemMutex);
    } else {
      Serial.println("⚠️ Could not acquire modem mutex, from networkTask");
    }

    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

// Main task to handle serial commands, heartbeat, and Modbus data
void mainTask(void *param) {
  Serial.println("Main Task Started...");
  for (;;) {
    
    // 💓 Heartbeat via MQTT queue
    if (millis() - lastHBPublishTime >= hbPublishInterval) {
    lastHBPublishTime = millis();
    bool acLineState = digitalRead(AC_LINE_PIN);

    MqttMessage hbMsg;
    snprintf(hbMsg.topic, MAX_TOPIC_LEN, MQTT_HB);
    snprintf(hbMsg.payload, MAX_MQTT_MSG_LEN, "%s,W:0,G:1,C:%d,SD:%d", DEVICE_ID, acLineState ? 1 : 0, USE_SD_CARD ? 1 : 0);

    xQueueSend(mqttQueue, &hbMsg, 0);
  }

    // 📊 Modbus Data via MQTT queue
    if (millis() - lastDataPublishTime >= dataPublishInterval) {
      lastDataPublishTime = millis();

      Serial.println("📤 Publishing Modbus Data....");

      MqttMessage dataMsg;
      snprintf(dataMsg.topic, MAX_TOPIC_LEN, MQTT_PUB);
      snprintf(dataMsg.payload, MAX_MQTT_MSG_LEN, "%s", DEVICE_ID);

      xQueueSend(mqttQueue, &dataMsg, 0);
    }
    
    vTaskDelay(pdMS_TO_TICKS(100)); // Yield for watchdog
  }
}

void mqttPublishTask(void *param) {
  Serial.println("MQTT Publish Task Started...");
  MqttMessage msg;

  for (;;) {
    if (mqtt.connected()) {
      if (xQueueReceive(mqttQueue, &msg, portMAX_DELAY) == pdTRUE) {
        if (xSemaphoreTake(modemMutex, pdMS_TO_TICKS(1000))) {
          if (mqtt.publish(msg.topic, msg.payload)) {
            Serial.printf("[MQTT] Published to %s: %s\n", msg.topic, msg.payload);
          } else {
            Serial.printf("[MQTT] Failed to publish to %s\n", msg.topic);
          }
          xSemaphoreGive(modemMutex);
        } else {
          Serial.println("⚠️ Could not acquire modem mutex in mqttPublishTask");
        }
      }
    } else {
      // Wait and retry after a short delay
      vTaskDelay(pdMS_TO_TICKS(1000));
    }
  }
}

// Function to check if it's the top of the hour
void setup() {
  // Initialize FastLED and Serial
  Serial.begin(115200);
  FastLED.addLeds<NEOPIXEL,LED_PIN>(leds,NUM_LEDS);
  
  // Gateway startup Indication
  leds[0]=CRGB::Red; 
  FastLED.show();
  delay(250);
  leds[0]=CRGB::Yellow;
  FastLED.show();
  delay(250);
  leds[0]=CRGB::Blue;
  FastLED.show();
  delay(250);
  leds[0]=CRGB::Black;
  FastLED.show();
  Serial.println("🔄 Starting Gateway...");
  delay(2000);

  // Initialize GSM modem
  Serial.println("🔄 Initializing GSM Modem...");
  SerialAT.begin(SIM_BAUD, SERIAL_8N1, MODEM_RX, MODEM_TX);
  pinMode(MODEM_PWR, OUTPUT);
  digitalWrite(MODEM_PWR, HIGH);
  delay(1000); // Wait for modem to power up

  // AC Line Status Pin
  pinMode(AC_LINE_PIN, INPUT);

  // Initialize MQTT client
  Serial.println("🔄 Initializing MQTT Client...");
  mqtt.setServer(broker, MQTT_PORT);
  mqtt.setCallback(mqttCallback);
  delay(1000); // Allow time for modem to initialize

  //Initalize Queues
  Serial.println("🔄 Initializing Queues...");
  mqttQueue = xQueueCreate(10, sizeof(MqttMessage));
  if (mqttQueue == NULL) {
    Serial.println("❌ Failed to create mqttQueue");
    while (1); // Stop here if failed
  }
  delay(500);

  // Initialize Semaphore for modem access
  Serial.println("🔄 Initializing Modem Mutex...");
  modemMutex = xSemaphoreCreateMutex();
  if (modemMutex == NULL) {
    Serial.println("❌ Failed to create modemMutex");
    while (true); // halt
  }
  delay(500);

  // Set up GSM power control
  Serial.println("Initializing Tasks...");
  xTaskCreatePinnedToCore(networkTask, "Network Task", 8 * 1024, NULL, 1, &networkTaskHandle, 0);
  xTaskCreatePinnedToCore(mainTask, "Main Task", 16 * 1024, NULL, 1, &mainTaskHandle, 1);
  xTaskCreatePinnedToCore(mqttPublishTask, "MQTT Pub Task", 6 * 1024, NULL, 1, NULL, 1);
  delay(500);
  Serial.println("✅ Gateway is Fully Ready!");

}

// Function to check if it's the top of the hour
void loop() {
  
}
