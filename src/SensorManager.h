#ifndef SENSOR_MANAGER_H
#define SENSOR_MANAGER_H

#include <Arduino.h>
#include <Wire.h>
#include <FreeRTOS.h>
#include "Definitions.h"

class SensorManager {
public:
    // 公开数据
    volatile int16_t ax_raw, ay_raw, az_raw, gx_raw, gy_raw, gz_raw;
    
    // 配置参数
    volatile uint16_t accelRange = 2;
    volatile uint16_t gyroRange = 250;
    float ACCEL_SENSITIVITY = 16384.0f;
    float GYRO_SENSITIVITY = 131.0f;

    SemaphoreHandle_t xDataMutex;

    void begin();
    void setRange(uint8_t newAccelRange, uint16_t newGyroRange);
    
    // 静态任务函数
    static void icmTask(void* param);

        bool isConnected = false;

private:

    void icm_write(uint8_t reg, uint8_t val);
    uint8_t icm_read(uint8_t reg);
    void updateSensitivity();

    bool checkConnection();    // 检查设备是否存在
    void initSensor();    // 初始化寄存器配置（分离出来以便重连使用）
    
};

#endif