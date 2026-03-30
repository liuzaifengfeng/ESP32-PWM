#ifndef WEB_MANAGER_H
#define WEB_MANAGER_H

#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <Update.h>
#include <HTTPUpdate.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include "Definitions.h"
#include "ConfigManager.h"
#include "LedManager.h"
#include "SensorManager.h"

class WebManager {
public:
    // 构造函数接收其他模块的指针，以便控制它们
    WebManager(ConfigManager* c, LedManager* l, SensorManager* s);

    void begin();

    // 静态任务函数，交给 FreeRTOS 跑
    static void networkTask(void* param);


private:
    WebServer server;
    WebSocketsServer webSocket;
    
    // 保存其他模块的引用
    ConfigManager* configMgr;
    LedManager* ledMgr;
    SensorManager* sensorMgr;

    void connectWiFi();
    void setupRoutes();
    void handleWebSocketMessage(uint8_t num, WStype_t type, uint8_t * payload, size_t length);
    void broadcastSensorData();
};

#endif