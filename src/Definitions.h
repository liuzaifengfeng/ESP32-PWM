#ifndef DEFINITIONS_H
#define DEFINITIONS_H

#include <Arduino.h>

const String FIRMWARE_VERSION = "5.1.1";

// 引脚定义
#define SDA_PIN 13
#define SCL_PIN 12
#define ICM_ADDR 0x69
#define LED_DATA_PIN 48
#define NUM_LEDS 1
#define WiFiEEPROM_SIZE 512
#define WiFiCONFIG_ADDR 0

struct Config {
  char ssid[32];
  char password[64];
};

#endif