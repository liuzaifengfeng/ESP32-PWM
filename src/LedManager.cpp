#include "LedManager.h"
#include <WiFi.h> // 需要检查WiFi状态

void LedManager::begin() {
    FastLED.addLeds<WS2812, LED_DATA_PIN, GRB>(leds, NUM_LEDS);
    FastLED.setBrightness(1); // 默认亮度
    
    // 启动LED更新任务
    xTaskCreate(updateTask, "LEDUpdateTask", 2048, this, 2, NULL);
}

void LedManager::setBrightness(uint8_t scale) {
    FastLED.setBrightness(scale);
    FastLED.show();
}

void LedManager::updateTask(void* param) {
    LedManager* lm = (LedManager*)param;
    while (1) {
        // 直接读取 WiFi 状态（虽然耦合了WiFi库，但暂时保持逻辑不变）
        if (WiFi.status() == WL_CONNECTED) {
            lm->leds[0] = CRGB::Green;
        } else {
            lm->leds[0] = CRGB::Red;
        }
        FastLED.show();
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}
