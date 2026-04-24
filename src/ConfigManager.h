#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include <EEPROM.h>
#include "Definitions.h"

class ConfigManager {
public:
    Config config;

    void begin() {
        EEPROM.begin(WiFiEEPROM_SIZE);
        load();
    }

    void load() {
        EEPROM.get(WiFiCONFIG_ADDR, config);
        // 简单的数据校验
        if (strlen(config.ssid) == 0 || (uint8_t)config.ssid[0] == 0xFF) {
            // 如果读取的SSID为空或为0xFF，重置为默认值
            Serial.println("Config not found or corrupted, resetting to default.");
            strcpy(config.ssid, "null123");
            strcpy(config.password, "1234567899");
            strcpy(config.mdnsName, "ESPPWM");
        } 
    }

    void save(const char* ssid, const char* password) {
        strlcpy(config.ssid, ssid, sizeof(config.ssid));
        strlcpy(config.password, password, sizeof(config.password));
        EEPROM.put(WiFiCONFIG_ADDR, config);
        EEPROM.commit();
    }

    void save(const char* ssid, const char* password, const char* mdnsName) {
        strlcpy(config.ssid, ssid, sizeof(config.ssid));
        strlcpy(config.password, password, sizeof(config.password));
        strlcpy(config.mdnsName, mdnsName, sizeof(config.mdnsName));
        EEPROM.put(WiFiCONFIG_ADDR, config);
        EEPROM.commit();
    }
};

#endif 