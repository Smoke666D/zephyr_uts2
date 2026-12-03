/**
 *  @file       lis3dh_app.c
 *
 *  @date       2026.12.03
 *  @author     Dymov Igor
 *
 *  @brief      Прикладной драйвер акселерометра LIS3DH
 *  @details    Обеспечивает настройку частоты опроса LIS3DH, обработку прерываний
 *              готовности данных (Data-Ready) и публикацию ускорений X, Y, Z в ZBUS.
 */

/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#include <zephyr/kernel.h>
#include <zephyr/zbus/zbus.h>
#include <zephyr/logging/log.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>

#include "system_define.h"
#include "system_bus_model.h"
#include "app_worker.h"

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/
LOG_MODULE_REGISTER(lis3dh_app, LOG_LEVEL_INF);

/***************************************************************************************************
 *                                          PRIVATE TYPES
 **************************************************************************************************/
typedef enum
{
    ACC_X_CH = 0,
    ACC_Y_CH = 1,
    ACC_Z_CH = 2,
    ACC_CH_CNT = 3,
} acc_channel_t;


 /**
 *  @brief Структура пакета измерений акселерометра по трем осям
 */
typedef struct mem_sens_data
{
    float value[ACC_CH_CNT];
} mem_sens_data_t;

/***************************************************************************************************
 *                                   PRIVATE FUNCTION PROTOTYPES
 **************************************************************************************************/
static void _trigger_handler(const struct device *_dev, const struct sensor_trigger *_trig);
static int  _accel_init(void);

/***************************************************************************************************
 *                                           PRIVATE DATA
 **************************************************************************************************/
ZBUS_CHAN_DEFINE(
    acc_data_chan,
    mem_sens_data_t,
    NULL,
    NULL,
    ZBUS_OBSERVERS_EMPTY,
    {0}
);

/***************************************************************************************************
 *                                        PRIVATE FUNCTIONS
 **************************************************************************************************/

/**
 *  @brief      Обработчик прерывания готовности данных (Data-Ready)
 *  @details    Считывает асинхронные данные ускорения по осям X, Y, Z по SPI,
 *              конвертирует их во float и публикует пакет в ZBUS.
 *
 *  @param      _dev  - Указатель на устройство сенсора
 *  @param      _trig - Указатель на структуру триггера
 */
static void _trigger_handler(const struct device *_dev, const struct sensor_trigger *_trig)
{
    ARG_UNUSED(_trig);

    struct sensor_value accel[ACC_CH_CNT];
    mem_sens_data_t msg;
    int rc;

    // 1. Вычитывание свежих данных из датчика по SPI по прерыванию
    rc = sensor_sample_fetch(_dev);
    if (rc < 0) 
    {
        LOG_ERR("[LIS3DH] Trigger fetch failed: %d\n", rc);
        return;
    }

    // 2. Получение каналов ускорения по осям X, Y, Z
    rc = sensor_channel_get(_dev, SENSOR_CHAN_ACCEL_XYZ, accel);
    if (rc < 0) 
    {
        LOG_ERR("[LIS3DH] Trigger channel get failed: %d\n", rc);
        return;
    }

    msg.value[ACC_X_CH] = sensor_value_to_float(&accel[ACC_X_CH]);
    msg.value[ACC_Y_CH] = sensor_value_to_float(&accel[ACC_Y_CH]);
    msg.value[ACC_Z_CH] = sensor_value_to_float(&accel[ACC_Z_CH]); 

    zbus_chan_pub(&acc_data_chan, &msg, K_NO_WAIT);   
}

/**
 *  @brief      Инициализация акселерометра LIS3DH
 *  @details    Проверяет готовность устройства, задает частоту сэмплирования ODR (25 Гц)
 *              и настраивает обработчик прерывания Data-Ready.
 *
 *  @return     int - Ноль при успехе, отрицательный код ошибки при сбое
 */
static int _accel_init(void)
{
    int ret;
    const struct device *const accel_dev = DEVICE_DT_GET(DT_NODELABEL(lis3dh));
    
    // 1. Проверка готовности датчика
    if (!device_is_ready(accel_dev)) 
    {
        LOG_ERR("Sensor LIS3DH device NOT ready!");
        return -ENODEV;
    }          

    // 2. Установка частоты ODR
    struct sensor_value odr = {25, 0}; // 25 Гц (прерывание каждые 40 мс)

    ret = sensor_attr_set(
        accel_dev, 
        SENSOR_CHAN_ACCEL_XYZ, 
        SENSOR_ATTR_SAMPLING_FREQUENCY, 
        &odr
    );

    if (ret < 0) 
    {
        LOG_INF("[LIS3DH] Failed to set ODR frequency: %d\n", ret);
    }
     
    // 3. Привязка прерывания Data-Ready
    struct sensor_trigger trig = 
    {
        .type = SENSOR_TRIG_DATA_READY,
        .chan = SENSOR_CHAN_ACCEL_XYZ,
    };

    ret = sensor_trigger_set(accel_dev, &trig, _trigger_handler);
    if (ret < 0) 
    {
        LOG_INF("[LIS3DH] Trigger set failed: %d\n", ret);
        return ret;
    }

    LOG_INF("[LIS3DH] Interrupt initialized at 25 Hz\n");        
       
    return ret;    
}

SYS_INIT(_accel_init, ACC_DEAMON_INIT_LEVEL, ACC_DEAMON_INIT_PRIOR);

SERVER_IN_CHANNEL_DEFINE(ACC_X, &acc_data_chan, ACC_X_CH, FLOAT_DATA);
SERVER_IN_CHANNEL_DEFINE(ACC_Y, &acc_data_chan, ACC_Y_CH, FLOAT_DATA);
SERVER_IN_CHANNEL_DEFINE(ACC_Z, &acc_data_chan, ACC_Z_CH, FLOAT_DATA);

/***************************************************************************************************
 *                                           END OF FILE
 **************************************************************************************************/