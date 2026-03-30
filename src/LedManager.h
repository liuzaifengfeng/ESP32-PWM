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
    void setPWM(uint8_t ID, uint8_t pwm);
    void setPWMWithFade(uint8_t ID, uint8_t targetPWM, uint16_t fadeTime);
    void setLogMapping(bool enable);
    bool getLogMapping();
    void togglePWM(uint8_t ID);
    uint8_t getPWM(uint8_t ID);
    static void updateTask(void* param);       // 任务函数必须是静态的，或者通过wrapper调用
    static void buttonTask(void* param);       // 按钮监听任务

private:
    uint8_t pwmValues[2] = {0, 0};
    bool pwmEnabled[2] = {false, false};
    bool logMappingEnabled = false;
    bool fading[2] = {false, false};
    uint8_t fadeTarget[2] = {0, 0};
    uint16_t fadeDuration[2] = {0, 0};
    uint32_t fadeStartTime[2] = {0, 0};
    uint8_t fadeStartValue[2] = {0, 0};
}; 

#endif