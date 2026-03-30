#include "SensorManager.h"
// ICM20602陀螺仪加速度传感器

void SensorManager::begin() {
    Wire.begin(SDA_PIN, SCL_PIN, (uint32_t)400000);
    
    // [关键] 设置超时，防止设备不连接时 I2C 驱动死锁
    // 单位是毫秒，20ms 对于 400kHz 已经非常宽裕
    #if defined(ESP32)
        Wire.setTimeOut(20); 
    #endif

    xDataMutex = xSemaphoreCreateMutex();

    // 初始检查连接
    if (checkConnection()) {
        initSensor();
        isConnected = true;
    } else {
        isConnected = false;
        Serial.println("ICM20602 Not Found!");
    }

    // 启动任务
    xTaskCreate(icmTask, "icm", 8192, this, 3, NULL);
}

// 新增：检测设备是否在线 (Ping)
bool SensorManager::checkConnection() {
    Wire.beginTransmission(ICM_ADDR);
    // endTransmission 返回 0 表示成功收到 ACK
    return (Wire.endTransmission() == 0);
}

// 新增：分离初始化逻辑
void SensorManager::initSensor() {
    // ICM 初始化序列
    icm_write(0x6B, 0x01);  // 退出睡眠
    icm_write(0x19, 0x00);
    icm_write(0x1A, 0x03);
    icm_write(0x1B, 0x00);
    icm_write(0x1C, 0x00);
    icm_write(0x1D, 0x00);
    
    updateSensitivity(); // 设置默认灵敏度
    
    // 如果之前保存过 Range 设置，可以在这里恢复，
    // 或者简单地调用一次 setRange 刷新现有配置
    setRange(accelRange, gyroRange);
}

// 写寄存器
void SensorManager::icm_write(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(ICM_ADDR);
    Wire.write(reg);
    Wire.write(val);
    Wire.endTransmission(); 
    // 注意：如果在写操作时断线，endTransmission 会受 setTimeOut 保护不会卡死
}

// 读寄存器
uint8_t SensorManager::icm_read(uint8_t reg) {
    Wire.beginTransmission(ICM_ADDR);
    Wire.write(reg);
    Wire.endTransmission(false);
    Wire.requestFrom((uint8_t)ICM_ADDR, (uint8_t)1);
    if (Wire.available()) {
        return Wire.read();
    }
    return 0xFF; // 读取失败返回 FF
}

void SensorManager::updateSensitivity() {
    switch(accelRange) {
        case 2: ACCEL_SENSITIVITY = 16384.0f; break;
        case 4: ACCEL_SENSITIVITY = 8192.0f; break;
        case 8: ACCEL_SENSITIVITY = 4096.0f; break;
        case 16: ACCEL_SENSITIVITY = 2048.0f; break;
        default: ACCEL_SENSITIVITY = 16384.0f; break;
    }
    switch(gyroRange) {
        case 250: GYRO_SENSITIVITY = 131.0f; break;
        case 500: GYRO_SENSITIVITY = 65.5f; break;
        case 1000: GYRO_SENSITIVITY = 32.8f; break;
        case 2000: GYRO_SENSITIVITY = 16.4f; break;
        default: GYRO_SENSITIVITY = 131.0f; break;
    }
}

// 设置传感器范围
void SensorManager::setRange(uint8_t newAccelRange, uint16_t newGyroRange) {
    xSemaphoreTake(xDataMutex, portMAX_DELAY);
    accelRange = newAccelRange;
    gyroRange = newGyroRange;

    // 只有在连接状态下才真正写入硬件
    if (isConnected) {
        // 设置加速度计
        uint8_t accelConfig = icm_read(0x1C) & 0xE7;
        if (newAccelRange == 4) accelConfig |= 0x08;
        else if (newAccelRange == 8) accelConfig |= 0x10;
        else if (newAccelRange == 16) accelConfig |= 0x18;
        icm_write(0x1C, accelConfig);

        // 设置陀螺仪
        uint8_t gyroConfig = icm_read(0x1B) & 0xE7;
        if (newGyroRange == 500) gyroConfig |= 0x08;
        else if (newGyroRange == 1000) gyroConfig |= 0x10;
        else if (newGyroRange == 2000) gyroConfig |= 0x18;
        icm_write(0x1B, gyroConfig);
    }

    updateSensitivity();
    xSemaphoreGive(xDataMutex);
}

// 核心传感任务
void SensorManager::icmTask(void* param) {
    SensorManager* sm = (SensorManager*)param;
    TickType_t xLast = xTaskGetTickCount();
    const TickType_t freq = pdMS_TO_TICKS(50); // 50ms 读取一次

    for (;;) {
        // 1. 如果已连接，尝试读取数据
        if (sm->isConnected) {
            Wire.beginTransmission(ICM_ADDR);
            Wire.write(0x3B);
            // endTransmission 返回非0代表 NACK 或错误
            if (Wire.endTransmission(false) != 0) {
                 sm->isConnected = false; // 发送寄存器地址失败，判定断线
            } else {
                // 请求 14 字节
                uint8_t count = Wire.requestFrom((uint8_t)ICM_ADDR, (uint8_t)14);
                
                if (count == 14) {
                    uint8_t buf[14];
                    for (int i = 0; i < 14; ++i) buf[i] = Wire.read();

                    int16_t ax = (buf[0] << 8) | buf[1];
                    int16_t ay = (buf[2] << 8) | buf[3];
                    int16_t az = (buf[4] << 8) | buf[5];
                    int16_t gx = (buf[8] << 8) | buf[9];
                    int16_t gy = (buf[10] << 8) | buf[11];
                    int16_t gz = (buf[12] << 8) | buf[13];

                    xSemaphoreTake(sm->xDataMutex, portMAX_DELAY);
                    sm->ax_raw = ax; sm->ay_raw = ay; sm->az_raw = az;
                    sm->gx_raw = gx; sm->gy_raw = gy; sm->gz_raw = gz;
                    xSemaphoreGive(sm->xDataMutex);
                } else {
                    // 读取字节数不足（可能是中途断开）
                    sm->isConnected = false; 
                }
            }
        }
        
        // 2. 如果未连接（或者刚刚判定断线）
        if (!sm->isConnected) {
            // 填充全1 (0xFFFF / -1)
            xSemaphoreTake(sm->xDataMutex, portMAX_DELAY);
            sm->ax_raw = -1; sm->ay_raw = -1; sm->az_raw = -1;
            sm->gx_raw = -1; sm->gy_raw = -1; sm->gz_raw = -1;
            xSemaphoreGive(sm->xDataMutex);

            // 尝试重连 (Ping)
            // 每次循环都尝试可能会稍微拖慢一点速度，如果需要可以加个计数器每1秒尝试一次

            if (sm->checkConnection()) {
                sm->initSensor(); // 重新写入配置
                sm->isConnected = true;
                // Serial.println("ICM20602 Reconnected!");
            }
        }

        xTaskDelayUntil(&xLast, freq);
    }
}
