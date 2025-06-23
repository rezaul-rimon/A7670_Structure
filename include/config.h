// This code is designed to run on an ESP32 device with a SIM7600 GSM module.
#define TINY_GSM_MODEM_SIM7600
#define TINY_GSM_USE_GPRS true
#define TINY_GSM_USE_WIFI false

//Libraries required for GSM, MQTT, and ESP-NOW functionality
#include <Arduino.h>
#include <TinyGsmClient.h>
#include <PubSubClient.h>
#include <HardwareSerial.h>
#include <freertos/FreeRTOS.h>
#include <FastLED.h>

//Gateway configuration
const char* DEVICE_ID = "SIM7600-Gateway";
#define USE_SD_CARD false

unsigned long lastDataPublishTime = 0;
const unsigned long dataPublishInterval = 1 * 60 * 1000;

unsigned long lastHBPublishTime = 0;
const unsigned long hbPublishInterval = 1 * 30 * 1000;

//FastLED library for controlling LEDs
#define LED_PIN 4
#define NUM_LEDS 1
CRGB leds[NUM_LEDS];
#define AC_LINE_PIN 34

// GSM settings
#define SerialAT Serial1
#define MODEM_TX 17
#define MODEM_RX 16
#define MODEM_PWR 15
#define SIM_BAUD 115200

const char apn[] = "blweb";
const char user[] = "";
const char pass[] = "";
bool gsmConnected = false;

// MQTT settings
const char* broker = "broker2.dma-bd.com";
const char* mqttUser = "broker2";
const char* mqttPass = "Secret!@#$1234";
char mqttSubTopic[64]; 
#define MQTT_PORT 1883
#define MQTT_HB "DMA/Sim7670/HB"
#define MQTT_PUB "DMA/Sim7670/PUB"
#define MQTT_SUB "DMA/Sim7670/SUB"

//Struct to hold message data
#define MAX_MQTT_MSG_LEN 128
#define MAX_TOPIC_LEN    64

typedef struct {
    char topic[MAX_TOPIC_LEN];
    char payload[MAX_MQTT_MSG_LEN];
} MqttMessage;