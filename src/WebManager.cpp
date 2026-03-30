#include "WebManager.h"

WebManager::WebManager(ConfigManager* c, LedManager* l, SensorManager* s)
    : server(80), webSocket(81), configMgr(c), ledMgr(l), sensorMgr(s) {}

void WebManager::begin() {

    // 1. 挂载 LittleFS
    if (!LittleFS.begin(true)) {
        Serial.println("LittleFS Mount Failed");
    }

    // 2. 启动 WiFi
    connectWiFi();

    // 3. 配置 WebSocket
    webSocket.begin();
    webSocket.onEvent([this](uint8_t num, WStype_t type, uint8_t * payload, size_t length){
        this->handleWebSocketMessage(num, type, payload, length);
    });

    // 4. 配置 Web 服务器路由
    setupRoutes();
    server.begin();

    // 5. 启动网络任务 (Core 0)
    xTaskCreatePinnedToCore( networkTask,"NetTask",16384,this,1,NULL,0);
}

// 连接 WiFi
void WebManager::connectWiFi() {
    WiFi.mode(WIFI_STA);
    //WiFi.begin(configMgr->config.ssid, configMgr->config.password);
    WiFi.begin("null123", "1234567899");
    Serial.print("Connecting to WiFi");
    // 这里为了简单先阻塞一下，生产环境可以用事件回调处理
    int retry = 0;
    while (WiFi.status() != WL_CONNECTED && retry < 20) {
        delay(500);
        Serial.print(".");
        retry++;
    }
    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("WiFi connected");
        Serial.println("IP address: " + WiFi.localIP().toString());
    } else {
        Serial.println("WiFi connection failed");
        Serial.println("SSID: " + String(configMgr->config.ssid));
        Serial.println("Password: " + String(configMgr->config.password));
        // 重置 ESP32
        ESP.restart();
    }
}

// 配置 Web 服务器路由
void WebManager::setupRoutes() {

    // 静态文件
    server.serveStatic("/", LittleFS, "/index.html");
    server.serveStatic("/index.html", LittleFS, "/index.html");
    server.serveStatic("/ICM.html", LittleFS, "/ICM.html");
    server.serveStatic("/favicon.png", LittleFS, "/favicon.png");
    
    //SystemInfo 接口
    server.on("/systeminfo", HTTP_GET, [this]() {

        unsigned long runTime = millis(); 
        unsigned long hours = runTime / (1000 * 60 * 60);
        unsigned long minutes = (runTime % (1000 * 60 * 60)) / (1000 * 60);
        unsigned long seconds = (runTime % (1000 * 60)) / 1000;

        // 使用 sprintf 格式化时间字符串 "00:00:00"
        char timeStr[16];
        sprintf(timeStr, "%02lu:%02lu:%02lu", hours, minutes, seconds);

        // 2. 构建 JSON 
        DynamicJsonDocument doc(1024); 

        doc["version"] = FIRMWARE_VERSION;
        doc["ip"] = WiFi.localIP().toString();
        doc["mac"] = WiFi.macAddress();         
        doc["runtime"] = String(timeStr);     
        doc["temperature"] = String(temperatureRead(), 2); 
        doc["wifiRssi"] = String(WiFi.RSSI());         
        doc["freeHeap"] = String(ESP.getFreeHeap());   
        doc["totalHeap"] = String(ESP.getHeapSize());  

        String response;
        serializeJson(doc, response);
        
        server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
        server.send(200, "application/json", response);

    });

    // 设置RGB接口
    server.on("/setBrightness", HTTP_POST, [this]() {
        if (server.hasArg("brightness")) {
            int val = server.arg("brightness").toInt();
            ledMgr->setBrightness(val);
            server.send(200, "text/plain", "OK");
        } else {
            server.send(400, "text/plain", "Missing value");
        }
    });

    // OTA 升级接口
    server.on("/update", HTTP_POST, [this](){
        // 1. 发送响应 (上传结束后的回调)
        server.send(200, "text/plain", (Update.hasError()) ? "FAIL" : "OK");
        // 只有在没有错误且上传完成时才重启
        if (!Update.hasError()) {
            ESP.restart();
        }
    }, [this](){
        // 2. 处理上传流 (上传过程中的回调)
        HTTPUpload& upload = server.upload();
        
        if (upload.status == UPLOAD_FILE_START) {
            // --- 核心修改开始 ---
            // 默认是更新固件 (U_FLASH)
            int command = U_FLASH;
            
            // 检查 URL 参数 ?type=fs，如果有则更新文件系统
            // 注意：LittleFS 更新也使用 U_SPIFFS 这个常量
            if (server.hasArg("type") && server.arg("type") == "fs") {
                command = U_SPIFFS; 
                Serial.println("Start updating Filesystem...");
            } else {
                Serial.println("Start updating Firmware...");
            }
            // --- 核心修改结束 ---

            if (!Update.begin(UPDATE_SIZE_UNKNOWN, command)) {
                Update.printError(Serial);
            }
        } else if (upload.status == UPLOAD_FILE_WRITE) {
            if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                Update.printError(Serial);
            }
        } else if (upload.status == UPLOAD_FILE_END) {
            if (Update.end(true)) { 
                Serial.printf("Update Success: %u\nRebooting...\n", upload.totalSize);
            } else {
                Update.printError(Serial);
            }
        }
    });

    // 云升级：JSON检查 + 手动流式OTA + MD5校验 + 进度喂狗 
    server.on("/cloud_update", HTTP_POST, [this]() {
        if (!server.hasArg("url")) {
            server.send(400, "text/plain", "Missing URL param");
            return;
        }

        String jsonUrl = server.arg("url");
        Serial.println("Checking update from: " + jsonUrl);

        // --- 第一步：获取 version.json ---
        HTTPClient http;
        WiFiClient clientForJson; 
        WiFiClientSecure clientForJsonSecure; 
        
        if (jsonUrl.startsWith("https://")) {
            clientForJsonSecure.setInsecure();
            http.begin(clientForJsonSecure, jsonUrl);
        } else {
            http.begin(clientForJson, jsonUrl);
        }

        int httpCode = http.GET();
        if (httpCode != 200) {
            server.send(500, "text/plain", "Failed to fetch JSON, code: " + String(httpCode));
            http.end();
            return;
        }

        String jsonPayload = http.getString();
        http.end(); // 关闭连接

        // --- 第二步：解析 JSON ---
        DynamicJsonDocument doc(1024);
        DeserializationError error = deserializeJson(doc, jsonPayload);
        if (error) {
            server.send(500, "text/plain", "JSON Parse Failed");
            return;
        }

        const char* remoteVersion = doc["version"];
        const char* binUrl = doc["url"];
        const char* binMd5 = doc["md5"];

        String currentVer = FIRMWARE_VERSION;
        Serial.printf("Current: %s, Remote: %s\n", currentVer.c_str(), remoteVersion);

        if (String(remoteVersion) == currentVer) {
            server.send(200, "text/plain", "Already up to date");
            return;
        }

        // --- 第三步：开始手动下载并更新 (替代 HTTPUpdate) ---
        Serial.println("Update found! Starting Manual OTA...");
        
        HTTPClient httpBin;
        WiFiClient clientBin;
        WiFiClientSecure clientBinSecure;
        String binUrlStr = String(binUrl);

        // 设置超长超时，防止下载一半断开
        if (binUrlStr.startsWith("https://")) {
            clientBinSecure.setInsecure();
            clientBinSecure.setTimeout(30000); 
            httpBin.begin(clientBinSecure, binUrlStr);
        } else {
            clientBin.setTimeout(30000);
            httpBin.begin(clientBin, binUrlStr);
        }

        int binCode = httpBin.GET();
        if (binCode != 200) {
            server.send(500, "text/plain", "Bin Download Failed: " + String(binCode));
            httpBin.end();
            return;
        }

        // 获取文件大小
        int contentLength = httpBin.getSize();
        if (contentLength <= 0) {
            server.send(500, "text/plain", "Invalid Content-Length");
            httpBin.end();
            return;
        }

        // 1. 设置 MD5 (关键步骤)
        if (binMd5 && strlen(binMd5) == 32 ) {
            Serial.printf("Expecting MD5: %s\n", binMd5);
            Update.setMD5(binMd5);
        } else {
            Serial.println("MD5 Check Disabled");

        }

        // 2. 开始 OTA (U_FLASH 表示更新固件)
        if (!Update.begin(contentLength, U_FLASH)) {
            server.send(500, "text/plain", "Update.begin Failed: " + String(Update.getError()));
            httpBin.end();
            return;
        }

        // 3. 流式写入 (带进度和喂狗)
        WiFiClient* stream = httpBin.getStreamPtr();
        uint8_t buff[1024] = { 0 };
        size_t written = 0;
        int last_percent = 0;

        while (httpBin.connected() && (written < contentLength)) {
            size_t size = stream->available();
            if (size) {
                // 读取网络数据
                int c = stream->readBytes(buff, ((size > sizeof(buff)) ? sizeof(buff) : size));
                
                // 写入 Flash
                if (Update.write(buff, c) != c) {
                     Update.printError(Serial);
                     break; 
                }
                
                written += c;

                // 计算进度
                int percent = (written * 100) / contentLength;
                if (percent >= last_percent + 10) { // 每10%打印一次
                    Serial.printf("OTA: %d%%\n", percent);
                    last_percent = percent;
                }

                // 【核心】喂狗，防止看门狗复位
                vTaskDelay(1); 
            } else {
                // 如果暂时没数据，等一会
                vTaskDelay(1);
            }
        }

        // 4. 结束更新
        if (Update.end()) {
            Serial.println("OTA Done!");
            if (Update.isFinished()) {
                Serial.println("Update successfully completed. Rebooting.");
                server.send(200, "text/plain", "Success");
                delay(1000);
                ESP.restart();
            } else {
                server.send(500, "text/plain", "Update not finished? Something went wrong.");
            }
        } else {
            String err = "Error #: " + String(Update.getError());
            Serial.println(err);
            server.send(500, "text/plain", err + " (MD5 Check Failed?)");
        }

        httpBin.end();
    });

    server.on("/favicon.ico", HTTP_GET, [this]() {
        if (LittleFS.exists("/favicon.png")) {
            File file = LittleFS.open("/favicon.png", "r");
            server.streamFile(file, "image/png");
            file.close();
        } else {
            server.send(204); // 返回空响应
        }
    });

}

// 处理 WebSocket 消息
void WebManager::handleWebSocketMessage(uint8_t num, WStype_t type, uint8_t * payload, size_t length) {
    switch(type) {
        case WStype_DISCONNECTED:
            Serial.printf("[%u] Disconnected!\n", num);
            break;
            
        case WStype_CONNECTED:
            {
                IPAddress ip = webSocket.remoteIP(num);
                Serial.printf("[%u] Connected from %s\n", num, ip.toString().c_str());
                
            }
            break;
            
        case WStype_TEXT:
            {
                String message = String((char*)payload);
                Serial.println("Received: " + message);
                
                if (!sensorMgr) return;

                //  量程设置 (SET_RANGE)
                else if (message.startsWith("SET_RANGE:")) {
                    int firstColon = message.indexOf(':');
                    int secondColon = message.indexOf(':', firstColon + 1);
                    if (secondColon != -1) {
                        String accelStr = message.substring(firstColon + 1, secondColon);
                        String gyroStr = message.substring(secondColon + 1);
                        uint16_t newAccelRange = accelStr.toInt();
                        uint16_t newGyroRange = gyroStr.toInt();
                        
                        Serial.printf("Range change requested: Accel=%d, Gyro=%d\n", newAccelRange, newGyroRange);
                        
                        // 校验逻辑保留
                        if ((newAccelRange == 2 || newAccelRange == 4 || newAccelRange == 8 || newAccelRange == 16) &&
                            (newGyroRange == 250 || newGyroRange == 500 || newGyroRange == 1000 || newGyroRange == 2000)) {
                            
                            // 调用 SensorManager 的方法设置量程
                            sensorMgr->setRange(newAccelRange, newGyroRange);
                        } else {
                            Serial.println("Invalid range values ignored");
                        }
                    }
                }
            }
            break;
            
        default:
            break;
    }
}

// 推送数据
void WebManager::broadcastSensorData() {
    // 只有当有客户端连接时才发送，节省资源
    if (webSocket.connectedClients() > 0) {
        
        // 1. 定义临时变量保存快照
        int16_t ax_r, ay_r, az_r, gx_r, gy_r, gz_r;
        float acc_sens, gyro_sens;
        uint16_t accRange, gyrRange;

        // 2. 快速读取数据（尽量缩短持锁时间）
        if (xSemaphoreTake(sensorMgr->xDataMutex, 5)) {
            // 原始数据
            ax_r = sensorMgr->ax_raw;
            ay_r = sensorMgr->ay_raw;
            az_r = sensorMgr->az_raw;
            gx_r = sensorMgr->gx_raw;
            gy_r = sensorMgr->gy_raw;
            gz_r = sensorMgr->gz_raw;
            

            // 配置参数
            acc_sens = sensorMgr->ACCEL_SENSITIVITY;
            gyro_sens = sensorMgr->GYRO_SENSITIVITY;
            accRange = sensorMgr->accelRange;
            gyrRange = sensorMgr->gyroRange;

            xSemaphoreGive(sensorMgr->xDataMutex);
        } else {
            return; // 如果拿不到锁，这次就不发了，防止卡顿
        }

        // 3. 构建旧版JSON 结构
        DynamicJsonDocument doc(2048); 
        
        doc["time"] = millis();
        doc["accel_range"] = accRange;
        doc["gyro_range"] = gyrRange;

        // 原始数据对象 (物理单位转换)
        JsonObject raw = doc.createNestedObject("raw");
        raw["ax"] = ax_r / acc_sens;
        raw["ay"] = ay_r / acc_sens;
        raw["az"] = az_r / acc_sens;
        raw["gx"] = gx_r / gyro_sens;
        raw["gy"] = gy_r / gyro_sens;
        raw["gz"] = gz_r / gyro_sens;

        // 4. 序列化并发送
        String jsonString;
        serializeJson(doc, jsonString);
        webSocket.broadcastTXT(jsonString);
    }
}

// 核心网络循环
void WebManager::networkTask(void* param) {
    WebManager* wm = (WebManager*)param;
    const TickType_t xFrequency = pdMS_TO_TICKS(50); 
    TickType_t xLastWakeTime = xTaskGetTickCount();

    for (;;) {
        // 1. 处理 HTTP 请求
        wm->server.handleClient();
        
        // 2. 处理 WebSocket
        wm->webSocket.loop();
        
        // 3. 推送数据
        wm->broadcastSensorData();

        // 这里的延时决定了网页刷新率，也防止看门狗复位
        vTaskDelayUntil(&xLastWakeTime, xFrequency); 
    }
}