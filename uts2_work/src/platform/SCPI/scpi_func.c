/**
 *  @file       output.c
 *  @headerfile output.h
 *
 *  @date       2026.11.10
 *  @author     Dymov Igor
 *
 *  @brief      Обработчики SCPI-команд управления силовыми выходами и мультиплексорами
 *  @details    Реализует команды установки и запроса состояния каналов питания,
 *              линий LIN, мультиплексоров JTAG/UART и дискретных выходов DOUT.
 */

/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/

#include <zephyr/sys/util.h>
#include "scpi_func.h"
#include "scpi/ieee488.h"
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


scpi_result_t cmd_bool_ch_state_async(scpi_t *_context, const scpi_choice_def_t * choices) 
{
    scpi_bool_t state;
    int32_t channel;

    // Считываем 1-й параметр: имя канала
    if (!SCPI_ParamChoice(_context, choices, &channel, TRUE)) 
    {
        return SCPI_RES_ERR;
    }

    // Считываем 2-й параметр: состояние (ON/OFF/1/0)
    if (!SCPI_ParamBool(_context, &state, TRUE)) 
    {
        return SCPI_RES_ERR;
    }
       
    SERVER_CH_SET_ASYC(channel, (bool)state);

    return SCPI_RES_OK;
}

scpi_result_t cmd_bool_ch_state_sync(scpi_t *_context, const scpi_choice_def_t * choices, struct k_sem * sem) 
{
    int32_t channel;
    scpi_bool_t state;
    uint8_t res = 0;

    if (!SCPI_ParamChoice(_context, choices, &channel, TRUE))
    {
        return SCPI_RES_ERR;
    }

    if (!SCPI_ParamBool(_context, &state, TRUE))
    {
        return SCPI_RES_ERR;
    }

    k_sem_reset(sem);

    SERVER_CH_SET_SYC(
        channel, 
        (uint32_t)(state ? 1 : 0), 
        sem, 
        &res
    );

    if (false 
        || k_sem_take(sem, K_MSEC(100)) != 0
        || res != 0
       ) 
    {
        SCPI_ErrorPush(_context, SCPI_ERROR_HARDWARE_ERROR);
        return SCPI_RES_ERR; 
    }
    
    return SCPI_RES_OK;
}

/* choices_array_size  - ARRAY_SIZE(choices). Поскольку scpi_choice_def_t содержит маркер SCPI_CHOICE_LIST_END, 
то размер массива на 1 больше чем реальное кол-во каналов. Внутри функции он уменьшается на 1
*/

scpi_result_t cmd_bool_ch_state_q(scpi_t *_context, const scpi_choice_def_t * choices, uint32_t choices_array_size ) 
{
    int32_t channel;
    bool val = false;
    int count = 0;

    while (SCPI_ParamChoice(_context, choices, &channel, FALSE)) 
    {    
        SYSTEM_BUS_GET(channel, &val);
        SCPI_ResultBool(_context, val);   
        count++;
    }
    if (count == 0)
    {
        for (int i = 0; i < choices_array_size - 1 ; i++) 
        {        
            SYSTEM_BUS_GET(choices[i].tag, &val);
            SCPI_ResultBool(_context, val);
        }
    }    
    return SCPI_RES_OK;
}


scpi_result_t cmd_float_ch_state_q(scpi_t *_context, const scpi_choice_def_t * choices, uint32_t choices_array_size ) 
{
    int32_t channel;
    float val = 0.0f;
    int count = 0;

    while (SCPI_ParamChoice(_context, choices, &channel, FALSE)) 
    {    
        SYSTEM_BUS_GET(channel, &val);
        SCPI_ResultFloat(_context, val);
        
        count++;
    }
    if (count == 0)
    {
        for (int i = 0; i < choices_array_size - 1 ; i++) 
        {        
            SYSTEM_BUS_GET(choices[i].tag, &val);
            SCPI_ResultFloat(_context, val);
        }
    }    
    return SCPI_RES_OK;
}