#ifndef DEFINITIONS_H
#define DEFINITIONS_H

#include <Arduino.h>

const String FIRMWARE_VERSION = "1.1.0";

// 引脚定义
#define PWM1_PIN 17
#define PWM2_PIN 18
#define PWM1_KEY_PIN 5
#define PWM2_KEY_PIN 4

#define LED_WIFI_PIN 2

#define LED_DATA_PIN 48
#define NUM_LEDS 8
#define WiFiEEPROM_SIZE 512
#define WiFiCONFIG_ADDR 0

struct Config {
  char ssid[32];
  char password[64];
  char mdnsName[32];
};

#endif