#include <Arduino.h>
#include "Definitions.h"
#include "ConfigManager.h"
#include "LedManager.h"
#include "SensorManager.h"
#include "WebManager.h"

// 实例化各个模块
ConfigManager configMgr;
LedManager ledMgr;
SensorManager sensorMgr;
WebManager webMgr(&configMgr, &ledMgr, &sensorMgr);

void setup() {
    Serial.begin(115200);
    
    // 按顺序初始化
    Serial.println("Initializing Config...");
    configMgr.begin();

    Serial.println("Initializing LED...");
    ledMgr.begin();

    Serial.println("Initializing Sensors...");
    sensorMgr.begin();

    Serial.println("Initializing Web & Network...");
    webMgr.begin(); 

    Serial.println("System Ready!");
}

void loop() {
    vTaskDelete(NULL); 
}