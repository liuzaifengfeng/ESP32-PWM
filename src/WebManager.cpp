#include "WebManager.h"

WebManager::WebManager(ConfigManager* c, LedManager* l)
    : server(80), webSocket(81), configMgr(c), ledMgr(l) {}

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
    WiFi.begin(configMgr->config.ssid, configMgr->config.password);// 连接 WiFi 
    Serial.print("Connecting to WiFi");
    Serial.println("SSID: " + String(configMgr->config.ssid) + " Password: " + String(configMgr->config.password));// 打印 SSID 和 密码
    // 这里为了简单先阻塞一下，生产环境可以用事件回调处理
    int retry = 0;
    while (WiFi.status() != WL_CONNECTED && retry < 20) {
        delay(500);
        Serial.print(".");
        retry++;
    }
    if (WiFi.status() == WL_CONNECTED) {
        digitalWrite(LED_WIFI_PIN, HIGH); // 连接成功后，WiFi LED 开启
        Serial.println("WiFi connected");
        Serial.println("IP address: " + WiFi.localIP().toString());
        
        // 启动 mDNS
        if (!MDNS.begin(configMgr->config.mdnsName)) {
            Serial.println("Error starting mDNS");
        } else {
            Serial.printf("mDNS started: %s.local\n", configMgr->config.mdnsName);
            MDNS.addService("http", "tcp", 80); // 添加这一行，注册 HTTP 服务
        }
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
    server.serveStatic("/favicon.png", LittleFS, "/favicon.png");
    server.serveStatic("/updata.txt", LittleFS, "/updata.txt");
    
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
        doc["mdnsName"] = String(configMgr->config.mdnsName);

        String response;
        serializeJson(doc, response);
        
        server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
        server.send(200, "application/json", response);

    });

    // 设置亮度接口
    server.on("/setBrightness", HTTP_POST, [this]() {
        if (server.hasArg("brightness")) {
            int val = server.arg("brightness").toInt();
            ledMgr->setBrightness(val);
            server.send(200, "text/plain", "OK");
        } else {
            server.send(400, "text/plain", "Missing value");
        }
    });

    // 设置RGB颜色接口
    server.on("/setColor", HTTP_POST, [this]() {
        if (server.hasArg("red") && server.hasArg("green") && server.hasArg("blue")) {
            int r = server.arg("red").toInt();
            int g = server.arg("green").toInt();
            int b = server.arg("blue").toInt();
            ledMgr->setColor(r, g, b);
            server.send(200, "text/plain", "OK");
        } else {
            server.send(400, "text/plain", "Missing values");
        }
    });
    
    // 设置PWM占空比接口
    server.on("/setPWM", HTTP_POST, [this]() {
        if (server.hasArg("id") && server.hasArg("value")) {
            int id = server.arg("id").toInt();
            int value = server.arg("value").toInt();
            ledMgr->setPWM(id, value);
            server.send(200, "text/plain", "OK");
        } else {
            server.send(400, "text/plain", "Missing values");
        }
    });
    
    // 设置PWM缓开缓闭接口
    server.on("/setPWMWithFade", HTTP_POST, [this]() {
        if (server.hasArg("id") && server.hasArg("value") && server.hasArg("fadeTime")) {
            int id = server.arg("id").toInt();
            int value = server.arg("value").toInt();
            int fadeTime = server.arg("fadeTime").toInt();
            ledMgr->setPWMWithFade(id, value, fadeTime);
            server.send(200, "text/plain", "OK");
        } else {
            server.send(400, "text/plain", "Missing values");
        }
    });
    
    // 设置对数映射接口
    server.on("/setLogMapping", HTTP_POST, [this]() {
        if (server.hasArg("enable")) {
            bool enable = server.arg("enable").toInt() == 1;
            ledMgr->setLogMapping(enable);
            server.send(200, "text/plain", "OK");
        } else {
            server.send(400, "text/plain", "Missing value");
        }
    });
    
    // 获取PWM状态接口
    server.on("/getPWMStatus", HTTP_GET, [this]() {
        DynamicJsonDocument doc(512);
        doc["pwm1"] = ledMgr->getPWM(0);
        doc["pwm2"] = ledMgr->getPWM(1);
        doc["logMapping"] = ledMgr->getLogMapping();
        
        String response;
        serializeJson(doc, response);
        server.send(200, "application/json", response);
    });
    
    // 切换PWM开关接口
    server.on("/togglePWM", HTTP_POST, [this]() {
        if (server.hasArg("id")) {
            int id = server.arg("id").toInt();
            ledMgr->togglePWM(id);
            server.send(200, "text/plain", "OK");
        } else {
            server.send(400, "text/plain", "Missing value");
        }
    });
    
    // 网络设置接口（包含 mDNS 名称修改）
    server.on("/setNetworkConfig", HTTP_POST, [this]() {
        if (server.hasArg("ssid") && server.hasArg("password") && server.hasArg("mdnsName")) {
            const char* ssid = server.arg("ssid").c_str();
            const char* password = server.arg("password").c_str();
            const char* mdnsName = server.arg("mdnsName").c_str();
            
            configMgr->save(ssid, password, mdnsName);
            server.send(200, "text/plain", "OK");
            // 重启设备以应用新配置
            delay(1000);
            ESP.restart();
        } else {
            server.send(400, "text/plain", "Missing values");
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
        DynamicJsonDocument doc(2048);
        DeserializationError error = deserializeJson(doc, jsonPayload);
        if (error) {
            server.send(500, "text/plain", "JSON Parse Failed");
            return;
        }

        const char* remoteVersion = doc["version"];
        String currentVer = FIRMWARE_VERSION;
        Serial.printf("Current: %s, Remote: %s\n", currentVer.c_str(), remoteVersion);

        if (String(remoteVersion) == currentVer) {
            server.send(200, "text/plain", "Already up to date");
            return;
        }

        // 解析 items 数组
        JsonArray items = doc["items"];
        String fsUrl, fsMd5, firmwareUrl, firmwareMd5;
        
        for (JsonVariant item : items) {
            String type = item["type"].as<const char*>();
            if (type == "fs") {
                fsUrl = item["url"].as<const char*>();
                fsMd5 = item["md5"].as<const char*>();
            } else if (type == "firmware") {
                firmwareUrl = item["url"].as<const char*>();
                firmwareMd5 = item["md5"].as<const char*>();
            }
        }

        // --- 第三步：开始更新 ---
        Serial.println("Update found! Starting Manual OTA...");
        
        // 首先更新 LittleFS
        if (!fsUrl.isEmpty()) {
            Serial.println("Updating LittleFS...");
            if (!updateOTA(fsUrl, fsMd5, U_SPIFFS)) {
                server.send(500, "text/plain", "LittleFS update failed");
                return;
            }
            Serial.println("LittleFS update completed");
        }
        
        // 然后更新固件
        if (!firmwareUrl.isEmpty()) {
            Serial.println("Updating Firmware...");
            if (!updateOTA(firmwareUrl, firmwareMd5, U_FLASH)) {
                server.send(500, "text/plain", "Firmware update failed");
                return;
            }
            Serial.println("Firmware update completed");
        }
        
        // 最后统一重启
        Serial.println("All updates completed. Rebooting...");
        server.send(200, "text/plain", "Success");
        delay(1000);
        ESP.restart();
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
            }
            break;
            
        default:
            break;
    }
}

// 执行 OTA 更新的辅助函数
bool WebManager::updateOTA(String url, String md5, int command) {
    HTTPClient httpBin;
    WiFiClient clientBin;
    WiFiClientSecure clientBinSecure;

    // 设置超长超时，防止下载一半断开
    if (url.startsWith("https://")) {
        clientBinSecure.setInsecure();
        clientBinSecure.setTimeout(30000); 
        httpBin.begin(clientBinSecure, url);
    } else {
        clientBin.setTimeout(30000);
        httpBin.begin(clientBin, url);
    }

    int binCode = httpBin.GET();
    if (binCode != 200) {
        Serial.printf("Bin Download Failed: %d\n", binCode);
        httpBin.end();
        return false;
    }

    // 获取文件大小
    int contentLength = httpBin.getSize();
    if (contentLength <= 0) {
        Serial.println("Invalid Content-Length");
        httpBin.end();
        return false;
    }

    // 1. 设置 MD5 (关键步骤)
    if (!md5.isEmpty() && md5.length() == 32 ) {
        Serial.printf("Expecting MD5: %s\n", md5.c_str());
        Update.setMD5(md5.c_str());
    } else {
        Serial.println("MD5 Check Disabled");
    }

    // 2. 开始 OTA
    if (!Update.begin(contentLength, command)) {
        Serial.printf("Update.begin Failed: %d\n", Update.getError());
        httpBin.end();
        return false;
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
    bool result = false;
    if (Update.end()) {
        Serial.println("OTA Done!");
        if (Update.isFinished()) {
            result = true;
        } else {
            Serial.println("Update not finished? Something went wrong.");
        }
    } else {
        String err = "Error #: " + String(Update.getError());
        Serial.println(err);
    }

    httpBin.end();
    return result;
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

        // 这里的延时决定了网页刷新率，也防止看门狗复位
        vTaskDelayUntil(&xLastWakeTime, xFrequency); 
    }
}