/**
 *  @file       scpi_sense.c
 *  @headerfile sense.h
 *
 *  @date       2026.12.03
 *  @author     Dymov Igor
 *
 *  @brief      Обработчики SCPI-команд подсистемы измерительных датчиков (SENSe)
 *  @details    Реализует SCPI-запросы считывания данных ускорений (SENSe:ACCeleration)
 *              и напряжений/температур АЦП (SENSe:VOLTage).
 */

/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include <zephyr/kernel.h>

#include "scpi/scpi.h"
#include "sense.h"
#include "system_bus_model.h"

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/

/***************************************************************************************************
 *                                          PRIVATE TYPES
 **************************************************************************************************/

/***************************************************************************************************
 *                                   PRIVATE FUNCTION PROTOTYPES
 **************************************************************************************************/

/***************************************************************************************************
 *                                           PRIVATE DATA
 **************************************************************************************************/
// Словарь параметров осей ускорения для парсера SCPI
static const scpi_choice_def_t accel_axis_choices[] = 
{
    {"X",   ACC_X},
    {"Y",   ACC_Y},
    {"Z",   ACC_Z},    
    SCPI_CHOICE_LIST_END
};

// Словарь каналов АЦП для парсера SCPI
static const scpi_choice_def_t adc_channel_choices[] = 
{
    {"VDD",    VDD},
    {"T_SENS", T_SENS},
    SCPI_CHOICE_LIST_END
};

/***************************************************************************************************
 *                                        PUBLIC FUNCTIONS
 **************************************************************************************************/

/**
 *  @brief      SCPI-запрос измерений ускорения (SENSe:ACCeleration[:DATA]?)
 *  @details    Считывает и возвращает значение ускорения по выбранной оси (X, Y, Z)
 *              или выводит подряд значения по всем осям, если параметр опущен.
 *
 *  @param      _context - Указатель на контекст парсера SCPI
 *
 *  @return     scpi_result_t - Всегда SCPI_RES_OK
 */
scpi_result_t cmd_sense_accel_q(scpi_t *_context)
{
    int32_t axis;

    // Считываем опциональный параметр оси (X, Y, Z)
    if (SCPI_ParamChoice(_context, accel_axis_choices, &axis, FALSE)) 
    {    
        float data = 0.0f;

        SYSTEM_BUS_GET(axis, &data);        
        SCPI_ResultFloat(_context, data);
    }
    else
    {
        float val = 0.0f;

        for (int i = 0; i < ARRAY_SIZE(accel_axis_choices) - 1; i++) 
        {        
            SYSTEM_BUS_GET(accel_axis_choices[i].tag, &val);
            SCPI_ResultFloat(_context, val);
        }
    }  

    return SCPI_RES_OK;
}

/**
 *  @brief      SCPI-запрос измерений напряжения и температуры (SENSe:VOLTage[:DC]?)
 *  @details    Считывает и возвращает значение выбранного канала АЦП (VDD, T_SENS)
 *              или последовательно выводит все доступные каналы.
 *
 *  @param      _context - Указатель на контекст парсера SCPI
 *
 *  @return     scpi_result_t - Всегда SCPI_RES_OK
 */
scpi_result_t cmd_sense_voltage_q(scpi_t *_context)
{
    int32_t channel;
    float volt_val = 0.0f;
    int count = 0;
    
    // 1. Запрос конкретных каналов из списка параметров
    while (SCPI_ParamChoice(_context, adc_channel_choices, &channel, FALSE)) 
    {
        SYSTEM_BUS_GET(channel, &volt_val);        
        SCPI_ResultFloat(_context, volt_val);
        count++;
    }

    // 2. Запрос всех доступных каналов АЦП при отсутствии параметров
    if (count == 0)
    {
        for (int ch = 0; ch < ARRAY_SIZE(adc_channel_choices) - 1; ch++) 
        {
            SYSTEM_BUS_GET(adc_channel_choices[ch].tag, &volt_val);                    
            SCPI_ResultFloat(_context, volt_val);
        }
    }

    return SCPI_RES_OK;
}

/***************************************************************************************************
 *                                           END OF FILE
 **************************************************************************************************/