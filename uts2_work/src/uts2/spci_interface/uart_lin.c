#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include "scpi/scpi.h"
#include "system_bus_model.h"
#include <zephyr/kernel.h>
#include "system_define.h"

#define UART_CH_COUNT      4
#define UART_RX_BUF_SIZE   100

K_MSGQ_DEFINE(lin1_rx_msgq, sizeof(uint8_t), UART_RX_BUF_SIZE, 4);
K_MSGQ_DEFINE(lin2_rx_msgq, sizeof(uint8_t), UART_RX_BUF_SIZE, 4);
K_MSGQ_DEFINE(lin3_rx_msgq, sizeof(uint8_t), UART_RX_BUF_SIZE, 4);
K_MSGQ_DEFINE(lin4_rx_msgq, sizeof(uint8_t), UART_RX_BUF_SIZE, 4);


static struct k_msgq *const lin_rx_queues[UART_CH_COUNT] = 
{
    &lin1_rx_msgq, 
    &lin2_rx_msgq, 
    &lin3_rx_msgq, 
    &lin4_rx_msgq
};

SYSTEM_BUS_ID state_ch[UART_CH_COUNT] = { LIN1_TX,LIN2_TX,LIN3_TX,LIN4_TX};



/* ========================================================================= */
/* 2. ПЕРЕДАЧА: UART:TRANsmit <1..4>, "<data>"                               */
/* ========================================================================= */
scpi_result_t cmd_uart_transmit(scpi_t *context)
{
    int32_t ch;
    const char *data_str;
    size_t len;

    if (!SCPI_ParamInt32(context, &ch, TRUE)) return SCPI_RES_ERR;
    if (ch < 1 || ch > UART_CH_COUNT) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    // Принимает строку в кавычках или символьные данные
    if (!SCPI_ParamCharacters(context, &data_str, &len, TRUE)) 
    {
        return SCPI_RES_ERR;
    }
    // Побайтовая отправка в аппаратный FIFO UART
    for (size_t i = 0; i < len; i++)
    {
        SYSTEM_BUS_SET_P(state_ch[ch-1],&data_str[i]);
    }

    return SCPI_RES_OK;
}

/* ========================================================================= */
/* 3. ПРИЕМ: UART:RECEive? <1..4>                                            */
/* ========================================================================= */
scpi_result_t cmd_uart_receive_q(scpi_t *context)
{
    int32_t ch;
    if (!SCPI_ParamInt32(context, &ch, TRUE)) return SCPI_RES_ERR;
    if (ch < 1 || ch > UART_CH_COUNT)
    {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }
    
    uint8_t index = 0;
    uint8_t temp_buf[UART_RX_BUF_SIZE];
    while (k_msgq_get(lin_rx_queues[ch - 1], &temp_buf[index], K_NO_WAIT) == 0) 
    {
        index++;        
    }


    if (index > 0) {
        SCPI_ResultCharacters(context, (const char *)temp_buf, index);
    } else {
        SCPI_ResultCharacters(context, "", 0); // Пустая строка при отсутствии данных
    }

    return SCPI_RES_OK;
}


/* ========================================================================= */
/* 4. СЧЕТЧИК И ОЧИСТКА БУФЕРА: UART:COUNt? и UART:CLEar                    */
/* ========================================================================= */
scpi_result_t cmd_uart_count_q(scpi_t *context)
{
    int32_t ch;
    if (!SCPI_ParamInt32(context, &ch, TRUE)) return SCPI_RES_ERR;
    if (ch < 1 || ch > UART_CH_COUNT) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    uint32_t count = k_msgq_num_used_get(lin_rx_queues[ch -1]);
    SCPI_ResultUInt32(context, count);
    return SCPI_RES_OK;
}

scpi_result_t cmd_uart_clear(scpi_t *context)
{
    int32_t ch;
    if (!SCPI_ParamInt32(context, &ch, TRUE)) return SCPI_RES_ERR;
    if (ch < 1 || ch > UART_CH_COUNT) 
    {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }
    k_msgq_purge(lin_rx_queues[ch -1]);
    
    return SCPI_RES_OK;
}


static void _lin1_rx_listener_cb(const struct zbus_channel *_chan)
{
    uint8_t _msg;
    SYSTEM_BUS_GET_P(LIN1_RX,&_msg);    
    k_msgq_put(&lin1_rx_msgq,&_msg,K_NO_WAIT);
}

static void _lin2_rx_listener_cb(const struct zbus_channel *_chan)
{
    uint8_t _msg;
    SYSTEM_BUS_GET_P(LIN2_RX,&_msg);    
    k_msgq_put(&lin2_rx_msgq,&_msg,K_NO_WAIT);
}

static void _lin3_rx_listener_cb(const struct zbus_channel *_chan)
{
    uint8_t _msg;
    SYSTEM_BUS_GET_P(LIN3_RX,&_msg);    
    k_msgq_put(&lin3_rx_msgq,&_msg,K_NO_WAIT);
}

static void _lin4_rx_listener_cb(const struct zbus_channel *_chan)
{
    uint8_t _msg;
    SYSTEM_BUS_GET_P(LIN4_RX,&_msg);    
    k_msgq_put(&lin4_rx_msgq,&_msg,K_NO_WAIT);
}



ZBUS_LISTENER_DEFINE(lin1_rx_listener, _lin1_rx_listener_cb);
ZBUS_LISTENER_DEFINE(lin2_rx_listener, _lin2_rx_listener_cb);
ZBUS_LISTENER_DEFINE(lin3_rx_listener, _lin3_rx_listener_cb);
ZBUS_LISTENER_DEFINE(lin4_rx_listener, _lin4_rx_listener_cb);

static int _spci_fd_can_init(void)
{

    bus_listener_attach(&lin1_rx_listener,LIN1_RX);
    bus_listener_attach(&lin2_rx_listener,LIN2_RX);
    bus_listener_attach(&lin3_rx_listener,LIN3_RX);
    bus_listener_attach(&lin4_rx_listener,LIN4_RX);
    return 0;
}

SYS_INIT(_spci_fd_can_init, SPCI_LIN_INIT_LEVEL, SPCI_LIN_INIT_PRIOR);