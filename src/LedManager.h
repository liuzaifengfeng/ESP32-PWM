#ifndef LED_MANAGER_H
#define LED_MANAGER_H

#include <FastLED.h>
#include "Definitions.h"

class LedManager {
public:
    CRGB leds[NUM_LEDS];
    
    void begin();
    void setBrightness(uint8_t scale);
    void setColor(uint8_t r, uint8_t g, uint8_t b);
    
    // 任务函数必须是静态的，或者通过wrapper调用
    static void updateTask(void* param);
};

#endif