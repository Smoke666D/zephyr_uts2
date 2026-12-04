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
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include "output.h"
#include "scpi/ieee488.h"
#include "system_bus_model.h"
#include "scpi_func.h"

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
static const scpi_choice_def_t out_channel_choices[] = 
{
    {"OD1", OD1},
    {"OD2", OD2},
    {"OD3", OD3},
    {"OD4", OD4},
    {"OD5", OD5},
    {"OD6", OD6},
    {"OD7", OD7},
    {"OD8", OD8},
    {"OD9", OD9},
    {"OD10", OD10},    
    {"OD11", OD11},    
    {"PU_ON3", IN3_PU_ON},
    {"PU_ON4", IN4_PU_ON},
    {"OUT_P", OUT_P},
    {"LIN1_PU", LIN1_PU},
    {"LIN2_PU", LIN2_PU},
    {"LIN_BREAK", LIN_BREAK},
    {"LIN_SLEEP", LIN_SLEEP},
    {"CAN1_STB", CAN1_STB},
    {"CAN2_STB", CAN2_STB},
    {"CAN3_STB", CAN3_STB},
    SCPI_CHOICE_LIST_END
};


/***************************************************************************************************
 *                                        PUBLIC FUNCTIONS
 **************************************************************************************************/

/**
 *  @brief      SCPI-команда установки состояния канала питания
 *  @details    Устанавливает логическое состояние выбранного силового канала.
 *
 *  @param      _context - Указатель на контекст парсера SCPI
 *
 *  @return     scpi_result_t - SCPI_RES_OK при успехе, SCPI_RES_ERR при ошибке
 */
scpi_result_t cmd_output_state(scpi_t *_context) 
{    
    return cmd_bool_ch_state_async(_context, out_channel_choices);
}

/**
 *  @brief      SCPI-запрос состояния канала питания
 *  @details    Возвращает состояние указанного канала или всех каналов питания.
 *
 *  @param      _context - Указатель на контекст парсера SCPI
 *
 *  @return     scpi_result_t - Всегда SCPI_RES_OK
 */
scpi_result_t cmd_output_state_q(scpi_t *_context) 
{
    return cmd_bool_ch_state_q(_context,out_channel_choices,   ARRAY_SIZE(out_channel_choices));
}


