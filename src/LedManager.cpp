#include "LedManager.h"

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

void LedManager::setColor(uint8_t r, uint8_t g, uint8_t b) {
    for (int i = 0; i < NUM_LEDS; i++) {
        leds[i] = CRGB(r, g, b);
    }
    FastLED.show();
}

void LedManager::updateTask(void* param) {
    LedManager* lm = (LedManager*)param;
    while (1) {
        // 空任务，颜色由setColor控制
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}
