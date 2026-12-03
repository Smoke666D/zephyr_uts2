/**
 *  @file       uart_4ch_driver.c
 *  @headerfile uart_4ch_driver.h
 *
 *  @date       2026.12.03
 *  @author     Dymov Igor
 *
 *  @brief      Драйвер 4-канального интерфейса UART / LIN
 *  @details    Обеспечивает независимую работу 4 каналов UART по прерываниям (TX/RX),
 *              управление очередями сообщений и интеграцию с системной шиной ZBUS.
 */

/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/
#include <stdbool.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <zephyr/zbus/zbus.h>
#include <zephyr/sys/util.h>
#include <zephyr/sys/iterable_sections.h>

#include "app_worker.h"
#include "system_bus_model.h"
#include "system_define.h"

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/
LOG_MODULE_REGISTER(uart_4ch_driver, LOG_LEVEL_INF);

// Очереди сообщений на передачу (TX) и прием (RX) для каждого LIN канала
K_MSGQ_DEFINE(lin1_deamon_tx_msgq, sizeof(uint8_t), 15, 4);
K_MSGQ_DEFINE(lin2_deamon_tx_msgq, sizeof(uint8_t), 15, 4);
K_MSGQ_DEFINE(lin3_deamon_tx_msgq, sizeof(uint8_t), 15, 4);
K_MSGQ_DEFINE(lin4_deamon_tx_msgq, sizeof(uint8_t), 15, 4);

K_MSGQ_DEFINE(lin1_deamon_rx_msgq, sizeof(uint8_t), 15, 4);
K_MSGQ_DEFINE(lin2_deamon_rx_msgq, sizeof(uint8_t), 15, 4);
K_MSGQ_DEFINE(lin3_deamon_rx_msgq, sizeof(uint8_t), 15, 4);
K_MSGQ_DEFINE(lin4_deamon_rx_msgq, sizeof(uint8_t), 15, 4);

/***************************************************************************************************
 *                                          PRIVATE TYPES
 **************************************************************************************************/
/**
 *  @brief Контекст управления каналом UART/LIN
 */
typedef struct uart_channel_context 
{
    const struct device *dev;      ///< Устройство UART из Devicetree
    struct k_msgq       *tx_msgq;  ///< Очередь сообщений на передачу (TX)
    struct k_msgq       *rx_msgq;  ///< Очередь сообщений на прием (RX)
} uart_channel_context_t;

/***************************************************************************************************
 *                                   PRIVATE FUNCTION PROTOTYPES
 **************************************************************************************************/
static void _lin_tx_handler(struct k_work *_work);
static void _uart_isr_callback(const struct device *_dev, void *_user_data);
static void _uart_rx_handler(struct k_work *_work);
static int  _uart_subsystem_init(void);

/***************************************************************************************************
 *                                           PRIVATE DATA
 **************************************************************************************************/
// Инициализация структуры контекстов 4 каналов согласно узлам DTS
static uart_channel_context_t uart_contexts[] = 
{
    { 
        .dev     = DEVICE_DT_GET(DT_NODELABEL(uart8)), 
        .tx_msgq = &lin1_deamon_tx_msgq, 
        .rx_msgq = &lin1_deamon_rx_msgq 
    },
    { 
        .dev     = DEVICE_DT_GET(DT_NODELABEL(uart9)), 
        .tx_msgq = &lin2_deamon_tx_msgq, 
        .rx_msgq = &lin2_deamon_rx_msgq 
    },
    { 
        .dev     = DEVICE_DT_GET(DT_NODELABEL(uart7)), 
        .tx_msgq = &lin3_deamon_tx_msgq, 
        .rx_msgq = &lin3_deamon_rx_msgq 
    },
    { 
        .dev     = DEVICE_DT_GET(DT_NODELABEL(uart5)), 
        .tx_msgq = &lin4_deamon_tx_msgq, 
        .rx_msgq = &lin4_deamon_rx_msgq 
    },
};

#define NUM_UART_CHANNELS ARRAY_SIZE(uart_contexts)

static struct k_work      uart_rx_task                              __attribute__((section("DTCM")));
static struct k_poll_event lin_tx_poll_events[NUM_UART_CHANNELS]    __attribute__((section("DTCM")));
static struct k_work_poll lin_tx_task                               __attribute__((section("DTCM")));

ZBUS_CHAN_DEFINE(
    lin1_rx_chan,
    uint8_t,
    NULL, 
    NULL, 
    ZBUS_OBSERVERS(), 
    ZBUS_MSG_INIT(0) 
);

ZBUS_CHAN_DEFINE(
    lin2_rx_chan,
    uint8_t,
    NULL, 
    NULL, 
    ZBUS_OBSERVERS(), 
    ZBUS_MSG_INIT(0) 
);

ZBUS_CHAN_DEFINE(
    lin3_rx_chan,
    uint8_t,
    NULL, 
    NULL, 
    ZBUS_OBSERVERS(), 
    ZBUS_MSG_INIT(0) 
);

ZBUS_CHAN_DEFINE(
    lin4_rx_chan,
    uint8_t,
    NULL, 
    NULL, 
    ZBUS_OBSERVERS(), 
    ZBUS_MSG_INIT(0) 
);

/***************************************************************************************************
 *                                            FUNCTIONS
 **************************************************************************************************/

/**
 *  @brief      Обработчик воркера передачи LIN TX
 *  @details    Проверяет готовность данных в очередях передачи всех каналов 
 *              и включает аппаратное прерывание TX при наличии байт.
 *
 *  @param      _work - Указатель на структуру задачи
 */
static void _lin_tx_handler(struct k_work *_work)
{    
    ARG_UNUSED(_work);

    for (int i = 0; i < NUM_UART_CHANNELS; i++) 
    {
        if (lin_tx_poll_events[i].state == K_POLL_STATE_MSGQ_DATA_AVAILABLE) 
        {
            lin_tx_poll_events[i].state = K_POLL_STATE_NOT_READY;
            uart_irq_tx_enable(uart_contexts[i].dev);
        }
    }

    app_worker_poll_submit(
        &lin_tx_task, 
        lin_tx_poll_events,
        ARRAY_SIZE(lin_tx_poll_events), 
        LIN_K_WORK
    );
}

/**
 *  @brief      Общий обработчик прерываний (ISR) UART
 *  @details    Выполняется в контексте прерывания, вычитывает RX FIFO в очередь 
 *              и отправляет следующий байт из очереди в TX FIFO.
 *
 *  @param      _dev       - Указатель на устройство UART
 *  @param      _user_data - Контекст канала UART
 */
static void _uart_isr_callback(const struct device *_dev, void *_user_data)
{
    uart_channel_context_t *ctx = (uart_channel_context_t *)_user_data;

    uart_irq_update(_dev);

    // ПЕРЕДАЧА (TX): железо готово принять следующий байт
    if (uart_irq_tx_ready(_dev)) 
    {
        uint8_t byte_to_send;

        if (k_msgq_get(ctx->tx_msgq, &byte_to_send, K_NO_WAIT) == 0) 
        {
            // Запись байта в аппаратный FIFO передатчика
            uart_fifo_fill(_dev, &byte_to_send, 1);
            LOG_INF("LIN BYTE SENT");
        } 
        else 
        {
            // Очередь пуста — отключаем прерывание TX
            uart_irq_tx_disable(_dev);
        }
    }

    // ПРИЕМ (RX): в аппаратном FIFO появились принятые байты
    if (uart_irq_rx_ready(_dev))
    {
        uint8_t received_byte;
        LOG_INF("LIN BYTE RECEIVED");

        int read_bytes = uart_fifo_read(_dev, &received_byte, 1);
        if (read_bytes > 0) 
        {
            // Сохранение принятого байта в RX-очередь
            k_msgq_put(ctx->rx_msgq, &received_byte, K_NO_WAIT);
        }

        app_worker_submit(&uart_rx_task, LIN_K_WORK);
    }
}

/**
 *  @brief      Обработчик воркера приема данных RX
 *  @details    Вычитывает данные из приемных очередей всех 4 каналов
 *              и публикует их в соответствующие каналы ZBUS.
 *
 *  @param      _work - Указатель на структуру задачи
 */
static void _uart_rx_handler(struct k_work *_work)
{
    ARG_UNUSED(_work);
    uint8_t data;

    const struct zbus_channel *rx_chans[NUM_UART_CHANNELS] = 
    {
        &lin1_rx_chan, 
        &lin2_rx_chan, 
        &lin3_rx_chan, 
        &lin4_rx_chan
    };

    for (int i = 0; i < NUM_UART_CHANNELS; i++)
    {
        while (k_msgq_get(uart_contexts[i].rx_msgq, &data, K_NO_WAIT) == 0) 
        {         
            zbus_chan_pub(rx_chans[i], &data, K_NO_WAIT);
        }
    }
}

/**
 *  @brief      Инициализация подсистемы 4-канального UART
 *  @details    Настраивает параметры скорости (19200, 8N1), прерывания, 
 *              события поллинга и запускает фоновые воркеры.
 *
 *  @return     int - Ноль при успешной инициализации
 */
static int _uart_subsystem_init(void)
{
    int ret;

    k_work_init(&uart_rx_task, _uart_rx_handler);
    
    // 1. Инициализация всех 4 UART каналов
    for (int i = 0; i < NUM_UART_CHANNELS; i++) 
    {
        uart_channel_context_t *ctx = &uart_contexts[i];

        if (!device_is_ready(ctx->dev)) 
        {
            LOG_ERR("LIN device %d is not ready!", i + 1);
            continue;
        }

        // Конфигурируем параметры UART (19200 бод, 8N1)
        struct uart_config uart_cfg = 
        {
            .baudrate  = 19200,
            .parity    = UART_CFG_PARITY_NONE,
            .stop_bits = UART_CFG_STOP_BITS_1,
            .data_bits = UART_CFG_DATA_BITS_8,
            .flow_ctrl = UART_CFG_FLOW_CTRL_NONE,
        };

        ret = uart_configure(ctx->dev, &uart_cfg);
        if (ret < 0) 
        {
            LOG_ERR("Failed to configure %d (err %d)", i, ret);
            continue;
        }

        // Регистрируем прерывания и коллбэк
        uart_irq_callback_user_data_set(ctx->dev, _uart_isr_callback, (void *)ctx);

        // Включаем прерывание по приему (RX)
        uart_irq_rx_enable(ctx->dev);

        LOG_INF("UART channel %d initialized with TX/RX queues and interrupts.", i + 1);
    }

    struct k_msgq *tx_queues[NUM_UART_CHANNELS] = 
    {
        &lin1_deamon_tx_msgq,
        &lin2_deamon_tx_msgq,
        &lin3_deamon_tx_msgq,
        &lin4_deamon_tx_msgq
    };

    for (int i = 0; i < NUM_UART_CHANNELS; i++)
    {
        k_poll_event_init(
            &lin_tx_poll_events[i],
            K_POLL_TYPE_MSGQ_DATA_AVAILABLE,
            K_POLL_MODE_NOTIFY_ONLY,
            tx_queues[i]
        );
    }

    k_work_poll_init(&lin_tx_task, _lin_tx_handler);    
    app_worker_poll_submit(
        &lin_tx_task, 
        lin_tx_poll_events,
        ARRAY_SIZE(lin_tx_poll_events), 
        LIN_K_WORK
    );

    return 0;
}

SYS_INIT(_uart_subsystem_init, LIN_DEAMON_INIT_LEVEL, LIN_DEAMON_INIT_PRIOR);

SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(LIN1_TX, &lin1_deamon_tx_msgq, UINT_DATA);
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(LIN2_TX, &lin2_deamon_tx_msgq, UINT_DATA);
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(LIN3_TX, &lin3_deamon_tx_msgq, UINT_DATA);
SERVER_OUT_QUEUE_ONLY_CHANNEL_DEFINE(LIN4_TX, &lin4_deamon_tx_msgq, UINT_DATA);

SERVER_CHANNEL_DEFINE(LIN1_RX, &lin1_rx_chan, 0, UINT_DATA);
SERVER_CHANNEL_DEFINE(LIN2_RX, &lin2_rx_chan, 0, UINT_DATA);
SERVER_CHANNEL_DEFINE(LIN3_RX, &lin3_rx_chan, 0, UINT_DATA);
SERVER_CHANNEL_DEFINE(LIN4_RX, &lin4_rx_chan, 0, UINT_DATA);

/***************************************************************************************************
 *                                           END OF FILE
 **************************************************************************************************/
