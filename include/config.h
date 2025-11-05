// Refactored and Improved Firmware for ESP32 with A7670 (SIM7600) Module
// Uses FreeRTOS, TinyGSM, and MQTT with improved GSM task logic, mutex handling, and power cycling

#define TINY_GSM_MODEM_SIM7600
#define TINY_GSM_USE_GPRS true
#define TINY_GSM_USE_WIFI false
#define TINY_GSM_DEBUG Serial  // Enable modem debug logs

#include <Arduino.h>
#include <TinyGsmClient.h>
#include <PubSubClient.h>
#include <HardwareSerial.h>
#include <freertos/FreeRTOS.h>
#include <FastLED.h>

// ========== Configuration ==========
const char* DEVICE_ID = "SIM7600-Gateway";
const char* APN = "blweb";
const char* BROKER = "broker2.dma-bd.com";
const char* MQTT_USER = "broker2";
const char* MQTT_PASS = "Secret!@#$1234";
#define MQTT_PORT 1883
#define MQTT_HB "DMA/Sim7670/HB"
#define MQTT_PUB "DMA/Sim7670/PUB"
#define MQTT_SUB "DMA/Sim7670/SUB"
#define USE_SD_CARD false

#define MAX_MQTT_MSG_LEN 128
#define MAX_TOPIC_LEN 64
#define SIM_BAUD 115200

#define MODEM_TX 17
#define MODEM_RX 16
#define MODEM_PWR 15
#define LED_PIN 4
#define NUM_LEDS 1
#define AC_LINE_PIN 34

#define GSM_BOOT_DELAY 8000
#define DATA_INTERVAL 60000
#define HB_INTERVAL 30000

// ========== Types & Globals ==========
typedef struct {
  char topic[MAX_TOPIC_LEN];
  char payload[MAX_MQTT_MSG_LEN];
} MqttMessage;