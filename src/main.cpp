#include<config.h>

HardwareSerial SerialAT(1);
TinyGsm modem(SerialAT);
TinyGsmClient gsmClient(modem);
PubSubClient mqtt(gsmClient);

CRGB leds[NUM_LEDS];
QueueHandle_t mqttQueue;
SemaphoreHandle_t modemMutex;
TaskHandle_t networkTaskHandle, mainTaskHandle;
char mqttSubTopic[64];
bool gsmConnected = false;
unsigned long lastDataPublish = 0, lastHbPublish = 0;

// ========== Power Control ==========
void powerOnModem() {
  pinMode(MODEM_PWR, OUTPUT);
  digitalWrite(MODEM_PWR, LOW);
  delay(100);
  digitalWrite(MODEM_PWR, HIGH);
}

void powerCycleGSM() {
  Serial.println("🔁 Power cycling GSM module...");
  powerOnModem();
  leds[0] = CRGB::Red;
  FastLED.show();
  vTaskDelay(pdMS_TO_TICKS(GSM_BOOT_DELAY));
  leds[0] = CRGB::Black;
  FastLED.show();
}

// ========== MQTT ==========
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String message = "";
  for (unsigned int i = 0; i < length; ++i) message += (char)payload[i];
  Serial.printf("[MQTT IN] %s: %s\n", topic, message.c_str());
  // Add command parsing logic here
}

void reconnectMqtt() {
  if (!mqtt.connected() && gsmConnected) {
    leds[0] = CRGB::Orange; FastLED.show();
    char clientId[32];
    snprintf(clientId, sizeof(clientId), "A7670E_%04X", random(0xFFFF));
    if (mqtt.connect(clientId, MQTT_USER, MQTT_PASS)) {
      Serial.println("[MQTT] Connected");
      snprintf(mqttSubTopic, sizeof(mqttSubTopic), "%s/%s", MQTT_SUB, DEVICE_ID);
      mqtt.subscribe(mqttSubTopic);
    } else {
      Serial.printf("[MQTT] Connect Failed (%d)\n", mqtt.state());
    }
    leds[0] = CRGB::Black; FastLED.show();
  }
}

// ========== Tasks ==========
void networkTask(void* param) {
  enum GsmState { INIT, CONNECTING, CONNECTED, ERROR } state = INIT;

  for (;;) {
    if (xSemaphoreTake(modemMutex, pdMS_TO_TICKS(1000))) {
      mqtt.loop();
      switch (state) {
        case INIT:
          modem.init();
          state = CONNECTING;
          break;
        case CONNECTING:
          if (modem.getSimStatus() == SIM_READY && modem.waitForNetwork()) {
            if (modem.gprsConnect(APN)) {
              gsmConnected = true;
              state = CONNECTED;
              Serial.println("[GSM] GPRS Connected");
            } else state = ERROR;
          } else state = ERROR;
          break;
        case CONNECTED:
          if (!modem.isGprsConnected()) {
            gsmConnected = false;
            state = ERROR;
          } else if (!mqtt.connected()) {
            reconnectMqtt();
          }
          break;
        case ERROR:
          gsmConnected = false;
          powerCycleGSM();
          state = INIT;
          break;
      }
      xSemaphoreGive(modemMutex);
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

void mainTask(void* param) {
  for (;;) {
    unsigned long now = millis();
    if (now - lastHbPublish > HB_INTERVAL) {
      lastHbPublish = now;
      MqttMessage hbMsg;
      snprintf(hbMsg.topic, MAX_TOPIC_LEN, MQTT_HB);
      snprintf(hbMsg.payload, MAX_MQTT_MSG_LEN, "%s,W:0,G:1,C:%d,SD:%d", DEVICE_ID, digitalRead(AC_LINE_PIN), USE_SD_CARD);
      xQueueSend(mqttQueue, &hbMsg, 0);
    }
    if (now - lastDataPublish > DATA_INTERVAL) {
      lastDataPublish = now;
      MqttMessage dataMsg;
      snprintf(dataMsg.topic, MAX_TOPIC_LEN, MQTT_PUB);
      snprintf(dataMsg.payload, MAX_MQTT_MSG_LEN, "%s", DEVICE_ID);
      xQueueSend(mqttQueue, &dataMsg, 0);
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

void mqttPublishTask(void* param) {
  MqttMessage msg;
  for (;;) {
    if (mqtt.connected() && xQueueReceive(mqttQueue, &msg, portMAX_DELAY) == pdTRUE) {
      if (xSemaphoreTake(modemMutex, pdMS_TO_TICKS(500))) {
        mqtt.publish(msg.topic, msg.payload);
        xSemaphoreGive(modemMutex);
      }
    }
  }
}

// ========== Setup ==========
void setup() {
  Serial.begin(115200);
  FastLED.addLeds<NEOPIXEL, LED_PIN>(leds, NUM_LEDS);
  pinMode(AC_LINE_PIN, INPUT);
  SerialAT.begin(SIM_BAUD, SERIAL_8N1, MODEM_RX, MODEM_TX);

  mqtt.setServer(BROKER, MQTT_PORT);
  mqtt.setCallback(mqttCallback);

  powerOnModem();
  delay(500);

  mqttQueue = xQueueCreate(10, sizeof(MqttMessage));
  modemMutex = xSemaphoreCreateMutex();

  xTaskCreatePinnedToCore(networkTask, "Network", 8192, NULL, 1, &networkTaskHandle, 0);
  xTaskCreatePinnedToCore(mainTask, "Main", 8192, NULL, 1, &mainTaskHandle, 1);
  xTaskCreatePinnedToCore(mqttPublishTask, "MQTT Pub", 4096, NULL, 1, NULL, 1);

  Serial.println("✅ System Ready");
  leds[0] = CRGB::Green; FastLED.show();
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(100));  // Prevent watchdog reset
}