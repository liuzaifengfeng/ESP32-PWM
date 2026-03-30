#include "LedManager.h"

void LedManager::begin() {
    FastLED.addLeds<WS2812, LED_DATA_PIN, GRB>(leds, NUM_LEDS);
    FastLED.setBrightness(1); // 默认亮度

    // 初始化WiFi LED
    pinMode(LED_WIFI_PIN, OUTPUT);
    digitalWrite(LED_WIFI_PIN, LOW); // 关闭WiFi LED
    
    // 初始化PWM引脚
    ledcSetup(0, 1000, 8); // 通道0，5kHz，8位分辨率
    ledcSetup(1, 1000, 8); // 通道1，5kHz，8位分辨率
    ledcAttachPin(PWM1_PIN, 0); // PWM1_PIN连接到通道0
    ledcAttachPin(PWM2_PIN, 1); // PWM2_PIN连接到通道1
    
    // 初始化按钮引脚
    pinMode(PWM1_KEY_PIN, INPUT_PULLUP);
    pinMode(PWM2_KEY_PIN, INPUT_PULLUP);
    
    // 启动LED更新任务
    xTaskCreate(updateTask, "LEDUpdateTask", 2048, this, 2, NULL);
    
    // 启动按钮监听任务
    xTaskCreate(buttonTask, "ButtonTask", 2048, this, 1, NULL);
}

void LedManager::setBrightness(uint8_t scale) {
    FastLED.setBrightness(scale);
    FastLED.show();
}

void LedManager::setColor(uint8_t r, uint8_t g, uint8_t b) {
    for (int i = 0; i < NUM_LEDS; i++) {
        leds[i] = CRGB(r, g, b);
    }
    FastLED.show();
}

void LedManager::setPWM(uint8_t ID, uint8_t pwm) {
    if (ID < 2) {
        // 应用对数映射
        if (logMappingEnabled) {
            // 对数映射：输入0-255，输出0-255，更符合人眼感知
            float normalized = pwm / 255.0f;
            float logValue = log10(1 + 9 * normalized) / log10(10);
            pwm = (uint8_t)(logValue * 255);
        }
        
        pwmValues[ID] = pwm;
        pwmEnabled[ID] = (pwm > 0);
        
        // 设置PWM值
        ledcWrite(ID, pwm);
    }
}

void LedManager::setPWMWithFade(uint8_t ID, uint8_t targetPWM, uint16_t fadeTime) {
    if (ID < 2) {
        fading[ID] = true;
        fadeStartValue[ID] = pwmValues[ID];
        fadeTarget[ID] = targetPWM;
        fadeDuration[ID] = fadeTime;
        fadeStartTime[ID] = millis();
    }
}

void LedManager::setLogMapping(bool enable) {
    logMappingEnabled = enable;
    // 重新应用当前PWM值，以应用新的映射
    for (int i = 0; i < 2; i++) {
        if (pwmEnabled[i]) {
            setPWM(i, pwmValues[i]);
        }
    }
}

bool LedManager::getLogMapping() {
    return logMappingEnabled;
}

void LedManager::togglePWM(uint8_t ID) {
    if (ID < 2) {
        if (pwmEnabled[ID]) {
            setPWM(ID, 0);
        } else {
            setPWM(ID, 128); // 默认亮度50%
        }
    }
}

uint8_t LedManager::getPWM(uint8_t ID) {
    if (ID < 2) {
        return pwmValues[ID];
    }
    return 0;
}

void LedManager::updateTask(void* param) {
    LedManager* lm = (LedManager*)param;
    while (1) {
        // 处理缓开缓闭
        for (int i = 0; i < 2; i++) {
            if (lm->fading[i]) {
                uint32_t currentTime = millis();
                uint32_t elapsedTime = currentTime - lm->fadeStartTime[i];
                
                if (elapsedTime >= lm->fadeDuration[i]) {
                    // 淡出完成
                    lm->setPWM(i, lm->fadeTarget[i]);
                    lm->fading[i] = false;
                } else {
                    // 计算当前PWM值
                    float progress = (float)elapsedTime / lm->fadeDuration[i];
                    uint8_t currentPWM = lm->fadeStartValue[i] + (lm->fadeTarget[i] - lm->fadeStartValue[i]) * progress;
                    lm->setPWM(i, currentPWM);
                }
            }
        }
        
        vTaskDelay(10 / portTICK_PERIOD_MS); // 10ms更新一次
    }
}

void LedManager::buttonTask(void* param) {
    LedManager* lm = (LedManager*)param;
    bool lastPwm1Key = HIGH;
    bool lastPwm2Key = HIGH;
    
    while (1) {
        // 读取按钮状态
        bool currentPwm1Key = digitalRead(PWM1_KEY_PIN);
        bool currentPwm2Key = digitalRead(PWM2_KEY_PIN);
        
        // 检测按钮下降沿（按下）
        if (currentPwm1Key == LOW && lastPwm1Key == HIGH) {
            lm->togglePWM(0);
            vTaskDelay(200 / portTICK_PERIOD_MS); // 消抖
        }
        
        if (currentPwm2Key == LOW && lastPwm2Key == HIGH) {
            lm->togglePWM(1);
            vTaskDelay(200 / portTICK_PERIOD_MS); // 消抖
        }
        
        // 保存当前状态
        lastPwm1Key = currentPwm1Key;
        lastPwm2Key = currentPwm2Key;
        
        vTaskDelay(50 / portTICK_PERIOD_MS); // 50ms检查一次
    }
}

