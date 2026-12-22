/**
 *  @file       scpi_can.c
 *  @headerfile scpi/scpi.h
 *  @headerfile system_define.h
 *  @headerfile system_bus_model.h
 *
 *  @date       2026.12.17
 *  @author     <Author Name> (<email>)
 *
 *  @brief      Обработчики SCPI-команд для управления шинами CAN и CAN FD
 *  @details    Модуль реализует SCPI-команды настройки скоростей (номинальной и фазы данных),
 *              включения/отключения каналов, режима listen-only, отправки классических и CAN FD
 *              кадров, а также вычитки, подсчёта, очистки RX-очередей и чтения статуса шин.
 */
/***************************************************************************************************
 *                                          INCLUDED FILES
 **************************************************************************************************/

#include "scpi/scpi.h"
#include "system_bus_model.h"
#include "system_define.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/drivers/can.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/

#define CAN_CH_COUNT       3
#define CAN_RX_MSGQ_DEPTH  32 // Буфер на 32 входящих кадра CAN FD
#define CAN_MSGQ_ALIGN     4
#define CAN_RAW_BUF_SIZE   256
#define CAN_RESP_BUF_SIZE  256
#define CAN_NOM_BAUD_MIN   20000
#define CAN_NOM_BAUD_MAX   1000000L
#define CAN_DATA_BAUD_MAX  8000000L
#define CAN_STD_ID_MAX     0x07FF

/***************************************************************************************************
 *                                          PRIVATE TYPES
 **************************************************************************************************/

/***************************************************************************************************
 *                                   PRIVATE FUNCTION PROTOTYPES
 **************************************************************************************************/

/// @brief Разбор строки байтов в шестнадцатеричном формате, разделённых пробелами
static size_t _parse_space_separated_hex(const char *const _p_str,
                                         const size_t      _str_len,
                                         uint8_t *const    _p_out,
                                         const size_t      _max_bytes);

/// @brief Чтение и проверка номера канала CAN из параметров SCPI
static bool _can_ch_param_get(scpi_t *const _p_ctx, int32_t *const _p_ch);

/// @brief Общая реализация отправки классического CAN или CAN FD кадра
static scpi_result_t _can_tx_msg_send(scpi_t *const _p_ctx, const bool _is_fd);

/// @brief Обработчик приёма сообщений канала CAN 1 по zbus
static void _can1_rx_listener_cb(const struct zbus_channel *const _p_chan);

/// @brief Обработчик приёма сообщений канала CAN 2 по zbus
static void _can2_rx_listener_cb(const struct zbus_channel *const _p_chan);

/// @brief Обработчик приёма сообщений канала CAN 3 по zbus
static void _can3_rx_listener_cb(const struct zbus_channel *const _p_chan);

/// @brief Инициализация подписок SCPI-модуля на каналы приёма CAN
static int _scpi_fd_can_init(void);

/***************************************************************************************************
 *                                          PRIVATE DATA
 **************************************************************************************************/

static const SYSTEM_BUS_ID can_baud_nom[CAN_CH_COUNT]   = {CAN1_BAUD_NOM,  CAN2_BAUD_NOM,  CAN3_BAUD_NOM};
static const SYSTEM_BUS_ID can_baud_data[CAN_CH_COUNT]  = {CAN1_BAUD_DATA, CAN2_BAUD_DATA, CAN3_BAUD_DATA};
static const SYSTEM_BUS_ID can_listen_ch[CAN_CH_COUNT]  = {CAN1_LIST,      CAN2_LIST,      CAN3_LIST};
static const SYSTEM_BUS_ID can_state_ch[CAN_CH_COUNT]   = {CAN1_STATE,     CAN2_STATE,     CAN3_STATE};
static const SYSTEM_BUS_ID can_tx_ch[CAN_CH_COUNT]      = {CAN1_TX,        CAN2_TX,        CAN3_TX};
static const SYSTEM_BUS_ID can_status_ch[CAN_CH_COUNT]  = {CAN1_STATUS,    CAN2_STATUS,    CAN3_STATUS};

// Очереди сообщений под кадры CAN FD (размер данных 64 байта при CONFIG_CAN_FD_MODE=y)
K_MSGQ_DEFINE(canfd1_rx_msgq, sizeof(system_can_message_t), CAN_RX_MSGQ_DEPTH, CAN_MSGQ_ALIGN);
K_MSGQ_DEFINE(canfd2_rx_msgq, sizeof(system_can_message_t), CAN_RX_MSGQ_DEPTH, CAN_MSGQ_ALIGN);
K_MSGQ_DEFINE(canfd3_rx_msgq, sizeof(system_can_message_t), CAN_RX_MSGQ_DEPTH, CAN_MSGQ_ALIGN);

/// @brief Таблица указателей на RX-очереди каналов CAN
static struct k_msgq *const can_rx_queues[CAN_CH_COUNT] =
{
    &canfd1_rx_msgq,
    &canfd2_rx_msgq,
    &canfd3_rx_msgq
};

ZBUS_LISTENER_DEFINE(can1_rx_listener, _can1_rx_listener_cb);
ZBUS_LISTENER_DEFINE(can2_rx_listener, _can2_rx_listener_cb);
ZBUS_LISTENER_DEFINE(can3_rx_listener, _can3_rx_listener_cb);

/***************************************************************************************************
 *                                           PUBLIC DATA
 **************************************************************************************************/

/***************************************************************************************************
 *                                          EXTERNAL DATA
 **************************************************************************************************/

/***************************************************************************************************
 *                                  EXTERNAL FUNCTION PROTOTYPES
 **************************************************************************************************/

/***************************************************************************************************
 *                                        PRIVATE FUNCTIONS
 **************************************************************************************************/

/**
 *  @brief      Разбор строки шестнадцатеричных байтов, разделённых пробелами
 *  @details    Преобразует текстовую строку вида "11 22 AA FF" в массив байтов.
 *              При обнаружении нечисловых символов или значения больше 0xFF возвращает 0.
 *
 *  @param      _p_str     - указатель на входную строку.
 *  @param      _str_len   - длина входной строки в символах.
 *  @param      _p_out     - указатель на выходной буфер байтов.
 *  @param      _max_bytes - максимальная вместимость выходного буфера.
 *
 *  @return     Количество успешно разобранных байтов (0 при пустой строке или ошибке синтаксиса).
 *
 *  @todo       Добавить явный признак ошибки синтаксиса для отличия пустых данных от невалидных.
 */
static size_t _parse_space_separated_hex(const char *const _p_str,
                                         const size_t      _str_len,
                                         uint8_t *const    _p_out,
                                         const size_t      _max_bytes)
{
    size_t      byte_cnt = 0;
    const char *p_cur    = _p_str;
    const char *p_end    = _p_str + _str_len;
    char       *p_next   = NULL;
    uint32_t    val      = 0;
    bool        is_valid = true;

    while (true
           && p_cur < p_end
           && byte_cnt < _max_bytes
           && is_valid == true
          )
    {
        // Пропускаем ведущие пробелы и символы табуляции
        while (true
               && p_cur < p_end
               && (false
                   || *p_cur == ' '
                   || *p_cur == '\t'
                  )
              )
        {
            p_cur++;
        }

        if (p_cur < p_end)
        {
            // Считываем один байт в шестнадцатеричном виде
            val = (uint32_t)strtoul(p_cur, &p_next, 16);

            // Если символ не был числом или значение больше одного байта (0xFF)
            if (false
                || p_next == p_cur
                || val > 0xFF
               )
            {
                byte_cnt = 0;
                is_valid = false;
            }
            else
            {
                _p_out[byte_cnt] = (uint8_t)val;
                byte_cnt++;
                p_cur = p_next;
            }
        }
    }

    return byte_cnt;
}

/**
 *  @brief      Чтение и проверка номера канала CAN из параметров SCPI
 *  @details    Извлекает обязательный целочисленный параметр и проверяет его принадлежность
 *              диапазону [1..CAN_CH_COUNT]. При выходе за пределы регистрирует ошибку SCPI.
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *  @param      _p_ch  - указатель для записи считанного номера канала.
 *
 *  @return     true, если номер канала считан и корректен; false в противном случае.
 */
static bool _can_ch_param_get(scpi_t *const _p_ctx, int32_t *const _p_ch)
{
    bool is_ok = false;

    if (SCPI_ParamInt32(_p_ctx, _p_ch, TRUE) == TRUE)
    {
        if (false
            || *_p_ch < 1
            || *_p_ch > CAN_CH_COUNT
           )
        {
            SCPI_ErrorPush(_p_ctx, SCPI_ERROR_DATA_OUT_OF_RANGE);
        }
        else
        {
            is_ok = true;
        }
    }

    return is_ok;
}

/**
 *  @brief      Формирование и отправка сообщения CAN / CAN FD из SCPI-команды
 *  @details    Считывает номер канала, идентификатор и строку hex-данных (для CAN FD также
 *              опциональный флаг BRS), формирует сообщение и отправляет его в шину модуля.
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *  @param      _is_fd - признак отправки кадра в формате CAN FD (true) или классического CAN (false).
 *
 *  @return     SCPI_RES_OK при успешной постановке кадра в очередь, иначе SCPI_RES_ERR.
 */
static scpi_result_t _can_tx_msg_send(scpi_t *const _p_ctx, const bool _is_fd)
{
    scpi_result_t        res        = SCPI_RES_ERR;
    int32_t              ch         = 0;
    uint32_t             can_id     = 0;
    const char          *p_data_str = NULL;
    size_t               str_len    = 0;
    scpi_bool_t          brs        = TRUE;
    char                 raw_buf[CAN_RAW_BUF_SIZE];
    system_can_message_t msg        = {0};
    size_t               byte_cnt   = 0;

    // 1. Канал (1..3)
    if (_can_ch_param_get(_p_ctx, &ch) == true)
    {
        // 2. Идентификатор CAN
        if (SCPI_ParamUInt32(_p_ctx, &can_id, TRUE) == TRUE)
        {
            // 3. Данные через пробел: "11 22 33 44 ..."
            if (SCPI_ParamCharacters(_p_ctx, &p_data_str, &str_len, TRUE) == TRUE)
            {
                if (_is_fd == true)
                {
                    SCPI_ParamBool(_p_ctx, &brs, FALSE);
                }

                if (str_len >= sizeof(raw_buf))
                {
                    SCPI_ErrorPush(_p_ctx, SCPI_ERROR_TOO_MUCH_DATA);
                }
                else
                {
                    memcpy(raw_buf, p_data_str, str_len);
                    raw_buf[str_len] = '\0';

                    // Разбираем строку байтов
                    byte_cnt = _parse_space_separated_hex(raw_buf,
                                                            str_len,
                                                            msg.data,
                                                            sizeof(msg.data));

                    if (_is_fd == true)
                    {
                        msg.flags = CAN_FRAME_FDF;
                        if (brs == TRUE)
                        {
                            msg.flags |= CAN_FRAME_BRS;
                        }
                    }
                    else
                    {
                        msg.flags = 0;
                    }

                    if (can_id > CAN_STD_ID_MAX)
                    {
                        // 29-битный расширенный идентификатор
                        msg.flags |= CAN_FRAME_IDE;
                    }

                    msg.id  = can_id;
                    msg.dlc = (uint8_t)byte_cnt;

                    SYSTEM_BUS_SET_P(can_tx_ch[ch - 1], &msg);
                    res = SCPI_RES_OK;
                }
            }
        }
    }

    return res;
}

/**
 *  @brief      Обработчик приёма сообщений канала CAN 1 по zbus
 *  @details    Извлекает сообщение из шины CAN1_RX и помещает его в локальную очередь приёма.
 *
 *  @param      _p_chan - указатель на канал zbus (не используется).
 */
static void _can1_rx_listener_cb(const struct zbus_channel *const _p_chan)
{
    system_can_message_t msg = {0};

    ARG_UNUSED(_p_chan);

    SYSTEM_BUS_GET_P(CAN1_RX, &msg);
    k_msgq_put(&canfd1_rx_msgq, &msg, K_NO_WAIT);
}

/**
 *  @brief      Обработчик приёма сообщений канала CAN 2 по zbus
 *  @details    Извлекает сообщение из шины CAN2_RX и помещает его в локальную очередь приёма.
 *
 *  @param      _p_chan - указатель на канал zbus (не используется).
 */
static void _can2_rx_listener_cb(const struct zbus_channel *const _p_chan)
{
    system_can_message_t msg = {0};

    ARG_UNUSED(_p_chan);

    SYSTEM_BUS_GET_P(CAN2_RX, &msg);
    k_msgq_put(&canfd2_rx_msgq, &msg, K_NO_WAIT);
}

/**
 *  @brief      Обработчик приёма сообщений канала CAN 3 по zbus
 *  @details    Извлекает сообщение из шины CAN3_RX и помещает его в локальную очередь приёма.
 *
 *  @param      _p_chan - указатель на канал zbus (не используется).
 */
static void _can3_rx_listener_cb(const struct zbus_channel *const _p_chan)
{
    system_can_message_t msg = {0};

    ARG_UNUSED(_p_chan);

    SYSTEM_BUS_GET_P(CAN3_RX, &msg);
    k_msgq_put(&canfd3_rx_msgq, &msg, K_NO_WAIT);
}

/**
 *  @brief      Инициализация подписок SCPI-модуля на каналы приёма CAN
 *  @details    Подключает слушатели zbus к каналам CAN1_RX, CAN2_RX и CAN3_RX при старте системы.
 *
 *  @return     Код результата инициализации (0 при успешном завершении).
 */
static int _scpi_fd_can_init(void)
{
    int init_res = 0;

    bus_listener_attach(&can1_rx_listener, CAN1_RX);
    bus_listener_attach(&can2_rx_listener, CAN2_RX);
    bus_listener_attach(&can3_rx_listener, CAN3_RX);

    return init_res;
}

SYS_INIT(_scpi_fd_can_init, SPCI_CAN_INIT_LEVEL, SPCI_CAN_INIT_PRIOR);

/***************************************************************************************************
 *                                        PUBLIC FUNCTIONS
 **************************************************************************************************/

/**
 *  @brief      Установка скорости обмена CAN:BAUDrate <1..3>, <nominal>[, <data_phase>]
 *  @details    Задаёт номинальную скорость арбитража (20 кбит/с..1 Мбит/с) и опционально
 *              скорость фазы данных CAN FD (от номинальной до 8 Мбит/с).
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешной установке скоростей, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_baud(scpi_t *const _p_ctx)
{
    scpi_result_t res          = SCPI_RES_ERR;
    int32_t       ch           = 0;
    int32_t       nominal_baud = 0;
    int32_t       data_baud    = 0;
    scpi_bool_t   has_data     = FALSE;

    if (_can_ch_param_get(_p_ctx, &ch) == true)
    {
        // 1. Номинальная скорость арбитража (например, 500000)
        if (SCPI_ParamInt32(_p_ctx, &nominal_baud, TRUE) == TRUE)
        {
            if (false
                || nominal_baud < CAN_NOM_BAUD_MIN
                || nominal_baud > CAN_NOM_BAUD_MAX
               )
            {
                SCPI_ErrorPush(_p_ctx, SCPI_ERROR_DATA_OUT_OF_RANGE);
            }
            else
            {
                // 2. Опциональная скорость фазы данных CAN FD (например, 2000000, 4000000, 5000000)
                has_data = SCPI_ParamInt32(_p_ctx, &data_baud, FALSE);
                if (true
                    && has_data == TRUE
                    && (false
                        || data_baud < nominal_baud
                        || data_baud > CAN_DATA_BAUD_MAX
                       )
                   )
                {
                    SCPI_ErrorPush(_p_ctx, SCPI_ERROR_DATA_OUT_OF_RANGE);
                }
                else
                {
                    SERVER_CH_SET(can_baud_nom[ch - 1], (uint32_t)nominal_baud);
                    if (has_data == TRUE)
                    {
                        SERVER_CH_SET(can_baud_data[ch - 1], (uint32_t)data_baud);
                    }

                    res = SCPI_RES_OK;
                }
            }
        }
    }

    return res;
}

/**
 *  @brief      Запрос скоростей обмена CAN:BAUDrate? <1..3>
 *  @details    Возвращает текущие значения номинальной скорости и скорости фазы данных
 *              в формате "<nominal>,<data_phase>".
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешном выполнении запроса, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_baud_q(scpi_t *const _p_ctx)
{
    scpi_result_t res          = SCPI_RES_ERR;
    int32_t       ch           = 0;
    uint32_t      nominal_baud = 0;
    uint32_t      data_baud    = 0;

    if (_can_ch_param_get(_p_ctx, &ch) == true)
    {
        SERVER_CH_GET(can_baud_nom[ch - 1],  &nominal_baud);
        SERVER_CH_GET(can_baud_data[ch - 1], &data_baud);

        SCPI_ResultUInt32(_p_ctx, nominal_baud);
        SCPI_ResultUInt32(_p_ctx, data_baud);
        res = SCPI_RES_OK;
    }

    return res;
}

/**
 *  @brief      Управление режимом прослушивания (listen-only) для канала CAN
 *  @details    Включает или отключает режим пассивного прослушивания шины без отправки ACK.
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешном применении настройки, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_listen(scpi_t *const _p_ctx)
{
    scpi_result_t res   = SCPI_RES_ERR;
    int32_t       ch    = 0;
    scpi_bool_t   state = FALSE;

    if (_can_ch_param_get(_p_ctx, &ch) == true)
    {
        if (SCPI_ParamBool(_p_ctx, &state, TRUE) == TRUE)
        {
            SERVER_CH_SET(can_listen_ch[ch - 1], (bool)state);
            res = SCPI_RES_OK;
        }
    }

    return res;
}

/**
 *  @brief      Запрос состояния режима прослушивания (listen-only) канала CAN
 *  @details    Возвращает логическое значение активности режима listen-only выбранного канала.
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешном выполнении запроса, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_listen_q(scpi_t *const _p_ctx)
{
    scpi_result_t res  = SCPI_RES_ERR;
    int32_t       ch   = 0;
    bool          data = false;

    if (_can_ch_param_get(_p_ctx, &ch) == true)
    {
        SERVER_CH_GET(can_listen_ch[ch - 1], &data);
        SCPI_ResultBool(_p_ctx, (scpi_bool_t)data);
        res = SCPI_RES_OK;
    }

    return res;
}

/**
 *  @brief      Включение/выключение канала CAN[:STATe] <1..3>, <ON|OFF>
 *  @details    Устанавливает рабочее состояние выбранного канала CAN.
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешной установке состояния, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_state(scpi_t *const _p_ctx)
{
    scpi_result_t res   = SCPI_RES_ERR;
    int32_t       ch    = 0;
    scpi_bool_t   state = FALSE;

    if (_can_ch_param_get(_p_ctx, &ch) == true)
    {
        if (SCPI_ParamBool(_p_ctx, &state, TRUE) == TRUE)
        {
            SERVER_CH_SET(can_state_ch[ch - 1], (bool)state);
            res = SCPI_RES_OK;
        }
    }

    return res;
}

/**
 *  @brief      Передача кадра CAN FD: CAN:TRANsmit <1..3>, <id>, <hex_data>[, <brs>]
 *  @details    Передаёт кадр с флагом CAN FD и опциональным переключением скорости BRS.
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешной постановке кадра на передачу, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_transmit_fd(scpi_t *const _p_ctx)
{
    scpi_result_t res = SCPI_RES_ERR;

    res = _can_tx_msg_send(_p_ctx, true);

    return res;
}

/**
 *  @brief      Передача классического кадра CAN
 *  @details    Передаёт стандартный или расширенный кадр CAN без флагов CAN FD.
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешной постановке кадра на передачу, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_transmit(scpi_t *const _p_ctx)
{
    scpi_result_t res = SCPI_RES_ERR;

    res = _can_tx_msg_send(_p_ctx, false);

    return res;
}

/**
 *  @brief      Вычитка принятого кадра CAN FD: CAN:RECEive? <1..3>
 *  @details    Извлекает один кадр из RX-очереди указанного канала и возвращает строку вида
 *              "0x<id>, <len>, <hex_bytes>" или "NONE", если очередь пуста.
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешном выполнении запроса, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_receive_q(scpi_t *const _p_ctx)
{
    scpi_result_t        res     = SCPI_RES_ERR;
    int32_t              ch      = 0;
    system_can_message_t msg     = {0};
    char                 resp_buf[CAN_RESP_BUF_SIZE];
    size_t               offset  = 0;
    int                  written = 0;
    size_t               max_len = 0;
    size_t               i       = 0;

    if (_can_ch_param_get(_p_ctx, &ch) == true)
    {
        if (k_msgq_get(can_rx_queues[ch - 1], &msg, K_NO_WAIT) == 0)
        {
            // Печатаем CAN_ID и длину данных: "0x123, 8, "
            written = snprintf(resp_buf,
                               sizeof(resp_buf),
                               "0x%X, %u, ",
                               (unsigned int)msg.id,
                               (uint32_t)msg.dlc);
            if (written > 0)
            {
                offset = ((size_t)written < sizeof(resp_buf)) ? (size_t)written : (sizeof(resp_buf) - 1);
            }

            max_len = ((size_t)msg.dlc <= sizeof(msg.data)) ? (size_t)msg.dlc : sizeof(msg.data);

            // Печатаем байты данных через пробел: "AA BB CC DD ..."
            for (i = 0; i < max_len; i++)
            {
                if (offset >= sizeof(resp_buf) - 2)
                {
                    break;
                }

                written = snprintf(resp_buf + offset,
                                   sizeof(resp_buf) - offset,
                                   (i == 0) ? "%02X" : " %02X",
                                   msg.data[i]);
                if (written <= 0)
                {
                    break;
                }

                offset += (size_t)written;
            }

            SCPI_ResultCharacters(_p_ctx, resp_buf, strlen(resp_buf));
        }
        else
        {
            SCPI_ResultCharacters(_p_ctx, "NONE", 4);
        }

        res = SCPI_RES_OK;
    }

    return res;
}

/**
 *  @brief      Запрос количества принятых кадров в RX-очереди канала CAN
 *  @details    Возвращает число сообщений, ожидающих вычитки в очереди выбранного канала.
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешном выполнении запроса, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_count_q(scpi_t *const _p_ctx)
{
    scpi_result_t res   = SCPI_RES_ERR;
    int32_t       ch    = 0;
    uint32_t      count = 0;

    if (_can_ch_param_get(_p_ctx, &ch) == true)
    {
        count = k_msgq_num_used_get(can_rx_queues[ch - 1]);
        SCPI_ResultUInt32(_p_ctx, count);
        res = SCPI_RES_OK;
    }

    return res;
}

/**
 *  @brief      Очистка RX-очереди канала CAN
 *  @details    Удаляет все накопленные входящие кадры из очереди выбранного канала.
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешной очистке очереди, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_clear(scpi_t *const _p_ctx)
{
    scpi_result_t res = SCPI_RES_ERR;
    int32_t       ch  = 0;

    if (_can_ch_param_get(_p_ctx, &ch) == true)
    {
        k_msgq_purge(can_rx_queues[ch - 1]);
        res = SCPI_RES_OK;
    }

    return res;
}

/**
 *  @brief      Запрос текущего состояния контроллера CAN
 *  @details    Возвращает текстовую мнемонику состояния шины (ACTIVE, WARNING, PASSIVE,
 *              BUS_OFF, STOPPED или UNKNOWN).
 *
 *  @param      _p_ctx - указатель на контекст парсера SCPI.
 *
 *  @return     SCPI_RES_OK при успешном выполнении запроса, иначе SCPI_RES_ERR.
 */
scpi_result_t cmd_can_status_q(scpi_t *const _p_ctx)
{
    scpi_result_t res    = SCPI_RES_ERR;
    int32_t       ch     = 0;
    uint32_t      status = 0;

    if (_can_ch_param_get(_p_ctx, &ch) == true)
    {
        SERVER_CH_GET(can_status_ch[ch - 1], &status);

        switch (status)
        {
            case CAN_ACTIVE:
                SCPI_ResultMnemonic(_p_ctx, "ACTIVE");
                break;
            case CAN_WARNING:
                SCPI_ResultMnemonic(_p_ctx, "WARNING");
                break;
            case CAN_PASSIVE:
                SCPI_ResultMnemonic(_p_ctx, "PASSIVE");
                break;
            case CAN_BUS_OFF:
                SCPI_ResultMnemonic(_p_ctx, "BUS_OFF");
                break;
            case CAN_STOPPED:
                SCPI_ResultMnemonic(_p_ctx, "STOPPED");
                break;
            default:
                SCPI_ResultMnemonic(_p_ctx, "UNKNOWN");
                break;
        }

        res = SCPI_RES_OK;
    }

    return res;
}

/***************************************************************************************************
 *                                           END OF FILE
 **************************************************************************************************/