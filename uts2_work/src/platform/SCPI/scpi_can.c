/**
 *  @file       scpi_can.c
 *  @headerfile scpi/scpi.h
 *  @headerfile system_define.h
 *  @headerfile system_bus_model.h
 *
 *  @date       2026.12.22
 *  @author     <Author Name> (<email>)
 *
 *  @brief      Обработчики SCPI-команд для управления шинами CAN и CAN FD
 *  @details    Модуль автоматически адаптируется под количество активных каналов в DTS (1..3)
 *              и режим сборки CONFIG_CAN_FD_MODE (Classic CAN / CAN FD). Реализует настройку
 *              скоростей, точек сэмплирования (nominal и data), режима listen-only, включение/
 *              отключение каналов, отправку кадров, работу с RX-очередями и чтение статуса.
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
 *                              АВТОДЕТЕКТ КАНАЛОВ В DEVICETREE
 **************************************************************************************************/
/*
 * Примечание: если CAN1_TX..CAN3_TX у вас объявлены как #define (а не enum),
 * можете заменить условия ниже на #ifdef CAN1_TX / CAN2_TX / CAN3_TX.
 * Для единого источника истины эти проверки удобно вынести в общий заголовок can_cfg.h.
 */
#if DT_NODE_HAS_STATUS(DT_NODELABEL(fdcan1), okay)
    #define CAN1_NODE DT_NODELABEL(fdcan1)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(can1), okay)
    #define CAN1_NODE DT_NODELABEL(can1)
#endif

#if DT_NODE_HAS_STATUS(DT_NODELABEL(fdcan2), okay)
    #define CAN2_NODE DT_NODELABEL(fdcan2)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(can2), okay)
    #define CAN2_NODE DT_NODELABEL(can2)
#endif

#if DT_NODE_HAS_STATUS(DT_NODELABEL(fdcan3), okay)
    #define CAN3_NODE DT_NODELABEL(fdcan3)
#elif DT_NODE_HAS_STATUS(DT_NODELABEL(can3), okay)
    #define CAN3_NODE DT_NODELABEL(can3)
#endif

#if defined(CAN1_NODE) || defined(CAN2_NODE) || defined(CAN3_NODE)

/***************************************************************************************************
 *                                           DEFINITIONS
 **************************************************************************************************/

#define CAN_MAX_CH_NUM        3
#define CAN_RX_MSGQ_DEPTH     32 // Буфер на 32 входящих кадра
#define CAN_MSGQ_ALIGN        4
#define CAN_RAW_BUF_SIZE      256
#define CAN_RESP_BUF_SIZE     256
#define CAN_SP_BUF_SIZE       16
#define CAN_NOM_BAUD_MIN      20000
#define CAN_NOM_BAUD_MAX      1000000L
#define CAN_DATA_BAUD_MAX     8000000L
#define CAN_SP_MIN            50.0f
#define CAN_SP_MAX            95.0f
#define CAN_STD_ID_MAX        0x07FF
#define CAN_CLASSIC_MAX_BYTES 8U

/***************************************************************************************************
 *                                          PRIVATE TYPES
 **************************************************************************************************/

/// @brief Компактные индексы только для скомпилированных каналов CAN
enum
{
#ifdef CAN1_NODE
    CAN_IDX_1,
#endif
#ifdef CAN2_NODE
    CAN_IDX_2,
#endif
#ifdef CAN3_NODE
    CAN_IDX_3,
#endif
    CAN_CH_COUNT
};

/// @brief Результат разбора строки шестнадцатеричных байтов
typedef enum
{
    HEX_PARSE_OK = 0,
    HEX_PARSE_ERR_SYNTAX,
    HEX_PARSE_ERR_TOO_LONG
} hex_parse_res_t;

/***************************************************************************************************
 *                                   PRIVATE FUNCTION PROTOTYPES
 **************************************************************************************************/

/// @brief Разбор строки байтов в шестнадцатеричном формате, разделённых пробелами
static hex_parse_res_t _parse_space_separated_hex(const char *const _p_str,
                                                  const size_t      _str_len,
                                                  uint8_t *const    _p_out,
                                                  const size_t      _max_bytes,
                                                  size_t *const     _p_byte_cnt);

/// @brief Чтение номера канала [1..3] из SCPI и преобразование во внутренний индекс
static bool _can_ch_idx_get(scpi_t *const _p_ctx, uint8_t *const _p_idx);

/// @brief Общая реализация отправки классического CAN или CAN FD кадра
static scpi_result_t _can_tx_msg_send(scpi_t *const _p_ctx, const bool _is_fd);

#ifdef CAN1_NODE
static void _can1_rx_listener_cb(const struct zbus_channel *const _p_chan);
#endif
#ifdef CAN2_NODE
static void _can2_rx_listener_cb(const struct zbus_channel *const _p_chan);
#endif
#ifdef CAN3_NODE
static void _can3_rx_listener_cb(const struct zbus_channel *const _p_chan);
#endif

static int _scpi_fd_can_init(void);

/***************************************************************************************************
 *                                          PRIVATE DATA
 **************************************************************************************************/

/// @brief Таблица отображения внешнего номера канала (1..3) во внутренний индекс (-1 если выключен)
static const int8_t can_ch_to_idx[CAN_MAX_CH_NUM] =
{
#ifdef CAN1_NODE
    CAN_IDX_1,
#else
    -1,
#endif
#ifdef CAN2_NODE
    CAN_IDX_2,
#else
    -1,
#endif
#ifdef CAN3_NODE
    CAN_IDX_3,
#else
    -1,
#endif
};

static const SYSTEM_BUS_ID can_baud_nom[CAN_CH_COUNT] =
{
#ifdef CAN1_NODE
    [CAN_IDX_1] = CAN1_BAUD_NOM,
#endif
#ifdef CAN2_NODE
    [CAN_IDX_2] = CAN2_BAUD_NOM,
#endif
#ifdef CAN3_NODE
    [CAN_IDX_3] = CAN3_BAUD_NOM,
#endif
};

static const SYSTEM_BUS_ID can_sp_ch[CAN_CH_COUNT] =
{
#ifdef CAN1_NODE
    [CAN_IDX_1] = CAN1_SP,
#endif
#ifdef CAN2_NODE
    [CAN_IDX_2] = CAN2_SP,
#endif
#ifdef CAN3_NODE
    [CAN_IDX_3] = CAN3_SP,
#endif
};

#if defined(CONFIG_CAN_FD_MODE)
static const SYSTEM_BUS_ID can_baud_data[CAN_CH_COUNT] =
{
#ifdef CAN1_NODE
    [CAN_IDX_1] = CAN1_BAUD_DATA,
#endif
#ifdef CAN2_NODE
    [CAN_IDX_2] = CAN2_BAUD_DATA,
#endif
#ifdef CAN3_NODE
    [CAN_IDX_3] = CAN3_BAUD_DATA,
#endif
};

static const SYSTEM_BUS_ID can_sp_data_ch[CAN_CH_COUNT] =
{
#ifdef CAN1_NODE
    [CAN_IDX_1] = CAN1_SP_DATA,
#endif
#ifdef CAN2_NODE
    [CAN_IDX_2] = CAN2_SP_DATA,
#endif
#ifdef CAN3_NODE
    [CAN_IDX_3] = CAN3_SP_DATA,
#endif
};
#endif /* CONFIG_CAN_FD_MODE */

static const SYSTEM_BUS_ID can_listen_ch[CAN_CH_COUNT] =
{
#ifdef CAN1_NODE
    [CAN_IDX_1] = CAN1_LIST,
#endif
#ifdef CAN2_NODE
    [CAN_IDX_2] = CAN2_LIST,
#endif
#ifdef CAN3_NODE
    [CAN_IDX_3] = CAN3_LIST,
#endif
};

static const SYSTEM_BUS_ID can_state_ch[CAN_CH_COUNT] =
{
#ifdef CAN1_NODE
    [CAN_IDX_1] = CAN1_STATE,
#endif
#ifdef CAN2_NODE
    [CAN_IDX_2] = CAN2_STATE,
#endif
#ifdef CAN3_NODE
    [CAN_IDX_3] = CAN3_STATE,
#endif
};

static const SYSTEM_BUS_ID can_tx_ch[CAN_CH_COUNT] =
{
#ifdef CAN1_NODE
    [CAN_IDX_1] = CAN1_TX,
#endif
#ifdef CAN2_NODE
    [CAN_IDX_2] = CAN2_TX,
#endif
#ifdef CAN3_NODE
    [CAN_IDX_3] = CAN3_TX,
#endif
};

static const SYSTEM_BUS_ID can_status_ch[CAN_CH_COUNT] =
{
#ifdef CAN1_NODE
    [CAN_IDX_1] = CAN1_STATUS,
#endif
#ifdef CAN2_NODE
    [CAN_IDX_2] = CAN2_STATUS,
#endif
#ifdef CAN3_NODE
    [CAN_IDX_3] = CAN3_STATUS,
#endif
};

#ifdef CAN1_NODE
K_MSGQ_DEFINE(canfd1_rx_msgq, sizeof(system_can_message_t), CAN_RX_MSGQ_DEPTH, CAN_MSGQ_ALIGN);
ZBUS_LISTENER_DEFINE(can1_rx_listener, _can1_rx_listener_cb);
#endif

#ifdef CAN2_NODE
K_MSGQ_DEFINE(canfd2_rx_msgq, sizeof(system_can_message_t), CAN_RX_MSGQ_DEPTH, CAN_MSGQ_ALIGN);
ZBUS_LISTENER_DEFINE(can2_rx_listener, _can2_rx_listener_cb);
#endif

#ifdef CAN3_NODE
K_MSGQ_DEFINE(canfd3_rx_msgq, sizeof(system_can_message_t), CAN_RX_MSGQ_DEPTH, CAN_MSGQ_ALIGN);
ZBUS_LISTENER_DEFINE(can3_rx_listener, _can3_rx_listener_cb);
#endif

/// @brief Таблица указателей на RX-очереди активных каналов CAN
static struct k_msgq *const can_rx_queues[CAN_CH_COUNT] =
{
#ifdef CAN1_NODE
    [CAN_IDX_1] = &canfd1_rx_msgq,
#endif
#ifdef CAN2_NODE
    [CAN_IDX_2] = &canfd2_rx_msgq,
#endif
#ifdef CAN3_NODE
    [CAN_IDX_3] = &canfd3_rx_msgq,
#endif
};

/***************************************************************************************************
 *                                        PRIVATE FUNCTIONS
 **************************************************************************************************/

/**
 *  @brief      Разбор строки шестнадцатеричных байтов, разделённых пробелами
 *  @details    Пустая строка (или состоящая только из пробелов) считается валидной (0 байт).
 *              Отдельно диагностирует ошибку синтаксиса и превышение максимальной длины.
 */
static hex_parse_res_t _parse_space_separated_hex(const char *const _p_str,
                                                  const size_t      _str_len,
                                                  uint8_t *const    _p_out,
                                                  const size_t      _max_bytes,
                                                  size_t *const     _p_byte_cnt)
{
    hex_parse_res_t res      = HEX_PARSE_OK;
    size_t          byte_cnt = 0;
    const char     *p_cur    = _p_str;
    const char     *p_end    = _p_str + _str_len;
    char           *p_next   = NULL;
    uint32_t        val      = 0;

    while (true
           && p_cur < p_end
           && res == HEX_PARSE_OK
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
            if (byte_cnt >= _max_bytes)
            {
                byte_cnt = 0;
                res      = HEX_PARSE_ERR_TOO_LONG;
            }
            else
            {
                val = (uint32_t)strtoul(p_cur, &p_next, 16);
                if (false
                    || p_next == p_cur
                    || val > 0xFFU
                   )
                {
                    byte_cnt = 0;
                    res      = HEX_PARSE_ERR_SYNTAX;
                }
                else
                {
                    _p_out[byte_cnt] = (uint8_t)val;
                    byte_cnt++;
                    p_cur = p_next;
                }
            }
        }
    }

    *_p_byte_cnt = byte_cnt;
    return res;
}

/**
 *  @brief      Чтение номера канала CAN [1..3] из SCPI и перевод во внутренний индекс
 */
static bool _can_ch_idx_get(scpi_t *const _p_ctx, uint8_t *const _p_idx)
{
    bool    is_ok = false;
    int32_t ch    = 0;

    if (SCPI_ParamInt32(_p_ctx, &ch, TRUE) == TRUE)
    {
        if (false
            || ch < 1
            || ch > CAN_MAX_CH_NUM
           )
        {
            SCPI_ErrorPush(_p_ctx, SCPI_ERROR_DATA_OUT_OF_RANGE);
        }
        else if (can_ch_to_idx[ch - 1] < 0)
        {
            // Канал 1..3 валиден по номеру, но отключён в DTS / не собран
            SCPI_ErrorPush(_p_ctx, SCPI_ERROR_HARDWARE_ERROR);
        }
        else
        {
            *_p_idx = (uint8_t)can_ch_to_idx[ch - 1];
            is_ok   = true;
        }
    }

    return is_ok;
}

/**
 *  @brief      Формирование и отправка сообщения CAN / CAN FD из SCPI-команды
 */
static scpi_result_t _can_tx_msg_send(scpi_t *const _p_ctx, const bool _is_fd)
{
    scpi_result_t        res        = SCPI_RES_ERR;
    uint8_t              idx        = 0;
    uint32_t             can_id     = 0;
    const char          *p_data_str = NULL;
    size_t               str_len    = 0;
    char                 raw_buf[CAN_RAW_BUF_SIZE];
    system_can_message_t msg        = {0};
    size_t               byte_cnt   = 0;
    size_t               max_bytes  = CAN_CLASSIC_MAX_BYTES;
    hex_parse_res_t      parse_res  = HEX_PARSE_OK;

#if defined(CONFIG_CAN_FD_MODE)
    scpi_bool_t          brs        = TRUE;
#else
    ARG_UNUSED(_is_fd);
#endif

    // 1. Канал (1..3)
    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        // 2. Идентификатор CAN (#H123 или десятичное число)
        if (SCPI_ParamUInt32(_p_ctx, &can_id, TRUE) == TRUE)
        {
            // 3. Данные через пробел: "11 22 33 44 ..."
            if (SCPI_ParamCharacters(_p_ctx, &p_data_str, &str_len, TRUE) == TRUE)
            {
#if defined(CONFIG_CAN_FD_MODE)
                if (_is_fd == true)
                {
                    max_bytes = sizeof(msg.data);
                    SCPI_ParamBool(_p_ctx, &brs, FALSE);
                }
#endif

                if (str_len >= sizeof(raw_buf))
                {
                    SCPI_ErrorPush(_p_ctx, SCPI_ERROR_TOO_MUCH_DATA);
                }
                else
                {
                    memcpy(raw_buf, p_data_str, str_len);
                    raw_buf[str_len] = '\0';

                    parse_res = _parse_space_separated_hex(raw_buf,
                                                           str_len,
                                                           msg.data,
                                                           max_bytes,
                                                           &byte_cnt);
                    if (parse_res == HEX_PARSE_ERR_SYNTAX)
                    {
                        SCPI_ErrorPush(_p_ctx, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
                    }
                    else if (parse_res == HEX_PARSE_ERR_TOO_LONG)
                    {
                        SCPI_ErrorPush(_p_ctx, SCPI_ERROR_TOO_MUCH_DATA);
                    }
                    else
                    {
                        msg.flags = 0;

#if defined(CONFIG_CAN_FD_MODE)
                        if (_is_fd == true)
                        {
                            msg.flags = CAN_FRAME_FDF;
                            if (brs == TRUE)
                            {
                                msg.flags |= CAN_FRAME_BRS;
                            }
                        }
#endif

                        if (can_id > CAN_STD_ID_MAX)
                        {
                            // 29-битный расширенный идентификатор
                            msg.flags |= CAN_FRAME_IDE;
                        }

                        msg.id  = can_id;
                        msg.dlc = (uint8_t)byte_cnt;

                        SYSTEM_BUS_SET_P(can_tx_ch[idx], &msg);
                        res = SCPI_RES_OK;
                    }
                }
            }
        }
    }

    return res;
}

#ifdef CAN1_NODE
static void _can1_rx_listener_cb(const struct zbus_channel *const _p_chan)
{
    system_can_message_t msg = {0};

    ARG_UNUSED(_p_chan);

    SYSTEM_BUS_GET_P(CAN1_RX, &msg);
    k_msgq_put(&canfd1_rx_msgq, &msg, K_NO_WAIT);
}
#endif

#ifdef CAN2_NODE
static void _can2_rx_listener_cb(const struct zbus_channel *const _p_chan)
{
    system_can_message_t msg = {0};

    ARG_UNUSED(_p_chan);

    SYSTEM_BUS_GET_P(CAN2_RX, &msg);
    k_msgq_put(&canfd2_rx_msgq, &msg, K_NO_WAIT);
}
#endif

#ifdef CAN3_NODE
static void _can3_rx_listener_cb(const struct zbus_channel *const _p_chan)
{
    system_can_message_t msg = {0};

    ARG_UNUSED(_p_chan);

    SYSTEM_BUS_GET_P(CAN3_RX, &msg);
    k_msgq_put(&canfd3_rx_msgq, &msg, K_NO_WAIT);
}
#endif

static int _scpi_fd_can_init(void)
{
#ifdef CAN1_NODE
    bus_listener_attach(&can1_rx_listener, CAN1_RX);
#endif
#ifdef CAN2_NODE
    bus_listener_attach(&can2_rx_listener, CAN2_RX);
#endif
#ifdef CAN3_NODE
    bus_listener_attach(&can3_rx_listener, CAN3_RX);
#endif

    return 0;
}

SYS_INIT(_scpi_fd_can_init, SPCI_CAN_INIT_LEVEL, SPCI_CAN_INIT_PRIOR);

/***************************************************************************************************
 *                                        PUBLIC FUNCTIONS
 **************************************************************************************************/

/**
 *  @brief      Установка скорости обмена CAN:BAUDrate <1..3>, <nominal>[, <data_phase>]
 */
scpi_result_t cmd_can_baud(scpi_t *const _p_ctx)
{
    scpi_result_t res          = SCPI_RES_ERR;
    uint8_t       idx          = 0;
    int32_t       nominal_baud = 0;

#if defined(CONFIG_CAN_FD_MODE)
    int32_t       data_baud    = 0;
    scpi_bool_t   has_data     = FALSE;
#endif

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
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
#if defined(CONFIG_CAN_FD_MODE)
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
                    SERVER_CH_SET(can_baud_nom[idx], (uint32_t)nominal_baud);
                    if (has_data == TRUE)
                    {
                        SERVER_CH_SET(can_baud_data[idx], (uint32_t)data_baud);
                    }
                    res = SCPI_RES_OK;
                }
#else
                SERVER_CH_SET(can_baud_nom[idx], (uint32_t)nominal_baud);
                res = SCPI_RES_OK;
#endif
            }
        }
    }

    return res;
}

/**
 *  @brief      Запрос скоростей обмена CAN:BAUDrate? <1..3>
 */
scpi_result_t cmd_can_baud_q(scpi_t *const _p_ctx)
{
    scpi_result_t res          = SCPI_RES_ERR;
    uint8_t       idx          = 0;
    uint32_t      nominal_baud = 0;

#if defined(CONFIG_CAN_FD_MODE)
    uint32_t      data_baud    = 0;
#endif

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        SERVER_CH_GET(can_baud_nom[idx], &nominal_baud);
        SCPI_ResultUInt32(_p_ctx, nominal_baud);

#if defined(CONFIG_CAN_FD_MODE)
        SERVER_CH_GET(can_baud_data[idx], &data_baud);
        if (data_baud > 0U)
        {
            SCPI_ResultUInt32(_p_ctx, data_baud);
        }
#endif

        res = SCPI_RES_OK;
    }

    return res;
}

/**
 *  @brief      Установка Sample Point CAN:SAMPlepoint <1..3>, <nom_sp>[, <data_sp>]
 */
scpi_result_t cmd_can_sample_point(scpi_t *const _p_ctx)
{
    scpi_result_t res      = SCPI_RES_ERR;
    uint8_t       idx      = 0;
    float         sp_nom   = 0.0f;

#if defined(CONFIG_CAN_FD_MODE)
    float         sp_data  = 0.0f;
    scpi_bool_t   has_data = FALSE;
#endif

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        if (SCPI_ParamFloat(_p_ctx, &sp_nom, TRUE) == TRUE)
        {
            if (false
                || sp_nom < CAN_SP_MIN
                || sp_nom > CAN_SP_MAX
               )
            {
                SCPI_ErrorPush(_p_ctx, SCPI_ERROR_DATA_OUT_OF_RANGE);
            }
            else
            {
#if defined(CONFIG_CAN_FD_MODE)
                has_data = SCPI_ParamFloat(_p_ctx, &sp_data, FALSE);
                if (true
                    && has_data == TRUE
                    && (false
                        || sp_data < CAN_SP_MIN
                        || sp_data > CAN_SP_MAX
                       )
                   )
                {
                    SCPI_ErrorPush(_p_ctx, SCPI_ERROR_DATA_OUT_OF_RANGE);
                }
                else
                {
                    SERVER_CH_SET(can_sp_ch[idx], sp_nom);
                    if (has_data == TRUE)
                    {
                        SERVER_CH_SET(can_sp_data_ch[idx], sp_data);
                    }
                    res = SCPI_RES_OK;
                }
#else
                SERVER_CH_SET(can_sp_ch[idx], sp_nom);
                res = SCPI_RES_OK;
#endif
            }
        }
    }

    return res;
}

/**
 *  @brief      Запрос Sample Point CAN:SAMPlepoint? <1..3>
 */
scpi_result_t cmd_can_sample_point_q(scpi_t *const _p_ctx)
{
    scpi_result_t res     = SCPI_RES_ERR;
    uint8_t       idx     = 0;
    float         sp_nom  = 0.0f;
    char          buf[CAN_SP_BUF_SIZE];
    int           len     = 0;

#if defined(CONFIG_CAN_FD_MODE)
    float         sp_data = 0.0f;
#endif

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        SERVER_CH_GET(can_sp_ch[idx], &sp_nom);
        len = snprintf(buf, sizeof(buf), "%.1f", (double)sp_nom);
        if (len > 0)
        {
            SCPI_ResultCharacters(_p_ctx, buf, (size_t)len);
        }

#if defined(CONFIG_CAN_FD_MODE)
        SERVER_CH_GET(can_sp_data_ch[idx], &sp_data);
        if (sp_data > 0.0f)
        {
            len = snprintf(buf, sizeof(buf), "%.1f", (double)sp_data);
            if (len > 0)
            {
                SCPI_ResultCharacters(_p_ctx, buf, (size_t)len);
            }
        }
#endif

        res = SCPI_RES_OK;
    }

    return res;
}

/**
 *  @brief      Управление режимом listen-only канала CAN
 */
scpi_result_t cmd_can_listen(scpi_t *const _p_ctx)
{
    scpi_result_t res   = SCPI_RES_ERR;
    uint8_t       idx   = 0;
    scpi_bool_t   state = FALSE;

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        if (SCPI_ParamBool(_p_ctx, &state, TRUE) == TRUE)
        {
            SERVER_CH_SET(can_listen_ch[idx], (bool)state);
            res = SCPI_RES_OK;
        }
    }

    return res;
}

/**
 *  @brief      Запрос состояния режима listen-only канала CAN
 */
scpi_result_t cmd_can_listen_q(scpi_t *const _p_ctx)
{
    scpi_result_t res  = SCPI_RES_ERR;
    uint8_t       idx  = 0;
    bool          data = false;

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        SERVER_CH_GET(can_listen_ch[idx], &data);
        SCPI_ResultBool(_p_ctx, (scpi_bool_t)data);
        res = SCPI_RES_OK;
    }

    return res;
}

/**
 *  @brief      Включение/выключение канала CAN[:STATe] <1..3>, <ON|OFF>
 */
scpi_result_t cmd_can_state(scpi_t *const _p_ctx)
{
    scpi_result_t res   = SCPI_RES_ERR;
    uint8_t       idx   = 0;
    scpi_bool_t   state = FALSE;

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        if (SCPI_ParamBool(_p_ctx, &state, TRUE) == TRUE)
        {
            SERVER_CH_SET(can_state_ch[idx], (bool)state);
            res = SCPI_RES_OK;
        }
    }

    return res;
}

#if defined(CONFIG_CAN_FD_MODE)
/**
 *  @brief      Передача кадра CAN FD: CAN:TRANsmit:FD <1..3>, <id>, "<hex_data>"[, <brs>]
 */
scpi_result_t cmd_can_transmit_fd(scpi_t *const _p_ctx)
{
    scpi_result_t res = SCPI_RES_ERR;

    res = _can_tx_msg_send(_p_ctx, true);

    return res;
}
#endif /* CONFIG_CAN_FD_MODE */

/**
 *  @brief      Передача классического кадра CAN: CAN:TRANsmit <1..3>, <id>, "<hex_data>"
 */
scpi_result_t cmd_can_transmit(scpi_t *const _p_ctx)
{
    scpi_result_t res = SCPI_RES_ERR;

    res = _can_tx_msg_send(_p_ctx, false);

    return res;
}

/**
 *  @brief      Вычитка принятого кадра: CAN:RECEive? <1..3>
 */
scpi_result_t cmd_can_receive_q(scpi_t *const _p_ctx)
{
    scpi_result_t        res     = SCPI_RES_ERR;
    uint8_t              idx     = 0;
    system_can_message_t msg     = {0};
    char                 resp_buf[CAN_RESP_BUF_SIZE];
    size_t               offset  = 0;
    int                  written = 0;
    size_t               max_len = 0;
    size_t               i       = 0;

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        if (k_msgq_get(can_rx_queues[idx], &msg, K_NO_WAIT) == 0)
        {
            written = snprintf(resp_buf,
                               sizeof(resp_buf),
                               "0x%X, %u, ",
                               (unsigned int)msg.id,
                               (uint32_t)msg.dlc);
            if (written > 0)
            {
                offset = ((size_t)written < sizeof(resp_buf)) ? (size_t)written : (sizeof(resp_buf) - 1U);
            }

            max_len = ((size_t)msg.dlc <= sizeof(msg.data)) ? (size_t)msg.dlc : sizeof(msg.data);

            for (i = 0; i < max_len; i++)
            {
                if (offset >= (sizeof(resp_buf) - 4U))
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

            SCPI_ResultCharacters(_p_ctx, resp_buf, offset);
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
 */
scpi_result_t cmd_can_count_q(scpi_t *const _p_ctx)
{
    scpi_result_t res   = SCPI_RES_ERR;
    uint8_t       idx   = 0;
    uint32_t      count = 0;

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        count = k_msgq_num_used_get(can_rx_queues[idx]);
        SCPI_ResultUInt32(_p_ctx, count);
        res = SCPI_RES_OK;
    }

    return res;
}

/**
 *  @brief      Очистка RX-очереди канала CAN
 */
scpi_result_t cmd_can_clear(scpi_t *const _p_ctx)
{
    scpi_result_t res = SCPI_RES_ERR;
    uint8_t       idx = 0;

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        k_msgq_purge(can_rx_queues[idx]);
        res = SCPI_RES_OK;
    }

    return res;
}

/**
 *  @brief      Запрос текущего состояния контроллера CAN
 */
scpi_result_t cmd_can_status_q(scpi_t *const _p_ctx)
{
    scpi_result_t res    = SCPI_RES_ERR;
    uint8_t       idx    = 0;
    uint32_t      status = 0;

    if (_can_ch_idx_get(_p_ctx, &idx) == true)
    {
        SERVER_CH_GET(can_status_ch[idx], &status);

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

scpi_result_t cmd_can_reset(scpi_t *_context)
{
    ARG_UNUSED(_context);

    for (uint8_t idx = 0; idx < CAN_CH_COUNT; idx++)
    {
        // 1. Сбрасываем (очищаем) очередь принятых сообщений канала
        k_msgq_purge(can_rx_queues[idx]);
        // 2. Проверяем текущее состояние контроллера
        uint32_t status = 0;
        SERVER_CH_GET(can_status_ch[idx], &status);

        // Если контроллер работает или находится в аварии (не остановлен)
        if (status != (uint32_t)CAN_STOPPED)
        {
            // Выключаем (Bus-Off)
            SERVER_CH_SET(can_state_ch[idx], (bool)false);

            // Короткая пауза для завершения переходных процессов и сброса шины
            k_msleep(2);

            // Включаем обратно (контроллер реинициализируется с чистыми счетчиками ошибок)
            SERVER_CH_SET(can_state_ch[idx], (bool)true);
        }

    }

    return SCPI_RES_OK;
}


#endif /* defined(CAN1_NODE) || defined(CAN2_NODE) || defined(CAN3_NODE) */

/***************************************************************************************************
 *                                           END OF FILE
 **************************************************************************************************/