#include <zephyr/kernel.h>
#include "scpi/scpi.h"
#include "system_bus_model.h"
#include "scpi_func.h"


/* Словарь имен каналов для парсера SCPI */
static const scpi_choice_def_t din_channel_choices[] = {
    {"IN_GREAY", IN_GREY},
    {"IN_IGN",   IN_IGN},
    {"IN3",      IN3},
    {"IN4",      IN4},
    SCPI_CHOICE_LIST_END
};


static const scpi_choice_def_t din_pup_choices[] = {
    {"IN3", IN3_PU_ON},
    {"IN4",   IN4_PU_ON},    
    SCPI_CHOICE_LIST_END
};


/* ========================================================================= */
/* SCPI-КОЛБЭК: INPut:DIN[:STATe]? [<channel>]                               */
/* ========================================================================= */
scpi_result_t cmd_input_din_state_q(scpi_t *context)
{
    return cmd_bool_ch_state_q(context, din_channel_choices, ARRAY_SIZE(din_channel_choices));
}


uint32_t din_setting[4][2] =
{
    {IN_GREY_ON_GF,IN_GREY_OFF_GF},
    {IN_IGN_ON_GF, IN_IGN_OFF_GF},
    {IN_3_ON_GF,IN_3_OFF_GF},  
    {IN_4_ON_GF, IN_4_OFF_GF}
};

scpi_result_t cmd_input_din_filter(scpi_t *context)
{
    int32_t ch_idx;
    int32_t delay_on, delay_off;

    if (!SCPI_ParamChoice(context, din_channel_choices, &ch_idx, TRUE)) return SCPI_RES_ERR;
    if (!SCPI_ParamInt32(context, &delay_on, TRUE)) return SCPI_RES_ERR;
    if (!SCPI_ParamInt32(context, &delay_off, TRUE)) return SCPI_RES_ERR;

    // Диапазон антидребезга: от 1 до 5000 мс
    if (false 
        || delay_on < 1 
        || delay_on > 5000 
        || delay_off < 1 
        || delay_off > 5000
    )
     {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    SERVER_CH_SET(din_setting[ch_idx][0],(uint32_t)delay_on);
    SERVER_CH_SET(din_setting[ch_idx][1],(uint32_t)delay_off);

    return SCPI_RES_OK;
}


/* ========================================================================= */
/* КОЛБЭК УСТАНОВКИ: INPut:DIN:PULLup <channel>, <state>                     */
/* ========================================================================= */
scpi_result_t cmd_input_din_pullup(scpi_t *context)
{
    return cmd_bool_ch_state_async(context, din_pup_choices);
}

/* ========================================================================= */
/* КОЛБЭК ЗАПРОСА: INPut:DIN:PULLup? <channel>                               */
/* ========================================================================= */
scpi_result_t cmd_input_din_pullup_q(scpi_t *context)
{
    return cmd_bool_ch_state_q(context, din_pup_choices, ARRAY_SIZE(din_pup_choices));   
}