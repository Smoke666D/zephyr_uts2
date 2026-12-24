#include <stdint.h>
#include <stdbool.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/iterable_sections.h>
#include "system_bus_model.h"
#include "system_define.h"


/* Автогенерация этих символов гарантирована линкером GNU ld */
extern const struct system_bus_handler __start_param_routes[];
extern const struct system_bus_handler __stop_param_routes[];

/* RAM-кэш указателей на структуры обработчиков в ROM */
static const struct system_bus_handler *cache[SYSTEM_BUS_COUNT];// __dtcm_bss_section;

/**
 * @brief Функция автоинициализации кэша (вызывается до старта планировщика)
 */
static int system_bus_cache_init(void)
{

    for (const struct system_bus_handler *handler = __start_param_routes;
         handler < __stop_param_routes;
         handler++) 
    {         
        if (handler->bus_id < SYSTEM_BUS_COUNT) 
        {
            cache[handler->bus_id] = handler;
        }
    }
    return 0;
}


static inline const struct system_bus_handler * _get_valid_handler(SYSTEM_BUS_ID id)
{
    // 1. Проверка границ массива кэша
    if (id >= SYSTEM_BUS_COUNT)
    {
        return NULL;
    }

    const struct system_bus_handler *handler = cache[id];

    // 2. Проверка, что хендлер существует и у него задан валидный канал
    if (handler == NULL)        
    {
        return NULL;
    }

    return handler;
}




    
/* Внутренний помощник для валидации и получения доступа к каналу */
static inline bool _validate_and_claim_handler(SYSTEM_BUS_ID id, SYSTEM_BUS_DATA_TYPE _type, const struct system_bus_handler **out_handler, void **out_msg)
{
    if (id >= SYSTEM_BUS_COUNT) {
        return false;
    }

    // Проверяем что декспритор канала существует и канал нужного типа
    const struct system_bus_handler *handler = cache[id];
    if (handler == NULL || handler->channel_type != _type) {
        return false;
    }

    // Проверям что индекс канал не больше чем его размер
    size_t msg_size = zbus_chan_msg_size(handler->channel);
    if ((handler->system_index + 1) * sizeof(bool) > msg_size) {
        return false;
    }

    // Захватываем данные канала Zbus с таймаутом
    if (zbus_chan_claim(handler->channel, K_MSEC(10)) != 0) {
        return false;
    }

    *out_handler = handler;
    *out_msg = zbus_chan_msg(handler->channel);
    return true;
}


int bus_set_uart(SYSTEM_BUS_ID id,  uint8_t * _val)
{
    const struct system_bus_handler *handler = _get_valid_handler(id);
    if (false
        || handler == NULL 
        || _val == NULL
    ) 
    {
        return -EINVAL;
    }          
    
    if (handler->queue == NULL) 
    {
        return -ENODEV; // У этого канала нет очереди (например, это чистый датчик)
    }
    struct k_msgq *target_queue = (struct k_msgq *)handler->queue;
    uint8_t _request = *_val;
 
    return k_msgq_put(target_queue, &_request, K_MSEC(10));  
}


int bus_set_can(SYSTEM_BUS_ID id,  system_can_message_t * _val)
{
    const struct system_bus_handler *handler = _get_valid_handler(id);
    if (false
        || handler == NULL 
        || _val == NULL
    ) 
    {
        return -EINVAL;
    }          
    
    if (handler->queue == NULL) 
    {
        return -ENODEV; // У этого канала нет очереди (например, это чистый датчик)
    }
    struct k_msgq *target_queue = (struct k_msgq *)handler->queue;
    system_can_message_t _request = *_val;
 
    return k_msgq_put(target_queue, &_request, K_MSEC(10));  
}


int bus_get_uart(SYSTEM_BUS_ID id,  uint8_t * _val)
{
const struct system_bus_handler *handler = _get_valid_handler(id);
    if (false
        || handler == NULL 
        || _val == NULL
    ) 
    {
        return -EINVAL;
    } 
     const uint8_t *channel_msg = (const uint8_t *)zbus_chan_msg(handler->channel);
    if (channel_msg == NULL)
    {
        return -ENODEV;
    }   
     *_val = *channel_msg;  
    return 0;

}


int bus_get_can(SYSTEM_BUS_ID id,  system_can_message_t * _val)
{

const struct system_bus_handler *handler = _get_valid_handler(id);
    if (false
        || handler == NULL 
        || _val == NULL
    ) 
    {
        return -EINVAL;
    } 
     const system_can_message_t *channel_msg = (const system_can_message_t *)zbus_chan_msg(handler->channel);
    if (channel_msg == NULL)
    {
        return -ENODEV;
    }   
     *_val = *channel_msg;  
    return 0;
}


int serever_set_bool(SYSTEM_BUS_ID id, bool _val, struct k_sem * sync, uint8_t * ret)
{
    if (id >= SYSTEM_BUS_COUNT) 
    {
        return -ENODEV;;
    }
    // Проверяем что декспритор канала существует и канал нужного типа
    const struct system_bus_handler *handler = cache[id];
    if (false 
        || handler == NULL 
        || handler->channel_type != BOOL_DATA       
    ) 
    {
        return -ENODEV;
    }

    struct k_msgq *target_queue = (struct k_msgq *)handler->channel->user_data;
    if (target_queue == NULL) {
        return -ENODEV; // У этого канала нет очереди (например, это чистый датчик)
    }

    struct server_request _request =
    {
        .response = ret,
        .sync = sync,
        .value.sd_bool = _val,
        .id  = id,        
    };
    
    return k_msgq_put(target_queue, &_request, K_MSEC(10));
    
}

 int serever_set_u32(SYSTEM_BUS_ID id, uint32_t _val,struct k_sem * sync, uint8_t * ret)
 {
         if (id >= SYSTEM_BUS_COUNT) 
    {
        return -ENODEV;;
    }
    // Проверяем что декспритор канала существует и канал нужного типа
    const struct system_bus_handler *handler = cache[id];
    if (false 
        || handler == NULL 
        || handler->channel_type != UINT_DATA      
    ) 
    {
        return -ENODEV;
    }

    struct k_msgq *target_queue = (struct k_msgq *)handler->channel->user_data;
    if (target_queue == NULL) {
        return -ENODEV; // У этого канала нет очереди (например, это чистый датчик)
    }

    struct server_request _request =
    {
        .response = ret,
        .sync = sync,
        .value.sd_uint = _val,
        .id  = id,        
    };
    return k_msgq_put(target_queue, &_request, K_MSEC(10));
 }
 int serever_set_real(SYSTEM_BUS_ID id, float _val,struct k_sem * sync, uint8_t * ret)
 {
     if (id >= SYSTEM_BUS_COUNT) 
    {
        return -ENODEV;;
    }
    // Проверяем что декспритор канала существует и канал нужного типа
    const struct system_bus_handler *handler = cache[id];
    if (false 
        || handler == NULL 
        || handler->channel_type != FLOAT_DATA       
    ) 
    {
        return -ENODEV;
    }

    struct k_msgq *target_queue = (struct k_msgq *)handler->channel->user_data;
    if (target_queue == NULL) {
        return -ENODEV; // У этого канала нет очереди (например, это чистый датчик)
    }

    struct server_request _request =
    {
        .response = ret,
        .sync = sync,
        .value.sd_float = _val,
        .id  = id,        
    };
    return k_msgq_put(target_queue, &_request, K_MSEC(10));

 }
 

int bus_get_bool(SYSTEM_BUS_ID id, bool *_val)
{
    const struct system_bus_handler *handler;
    void *raw_msg;

    if (_val == NULL) 
    {
        return -EINVAL;
    }

    if (!_validate_and_claim_handler(id, BOOL_DATA,&handler, &raw_msg)) 
    {
        return -ENODEV;
    }

    // Читаем данные
    const bool *msg = (const bool *)raw_msg;
    *_val = msg[handler->system_index];

    // Освобождаем канал
    zbus_chan_finish(handler->channel);
    return 0;
}


int bus_get_u8(SYSTEM_BUS_ID id, uint8_t * _val)
{
    const struct system_bus_handler *handler;
    void *raw_msg;

    if (_val == NULL) 
    {
        return -EINVAL;
    }

    if (!_validate_and_claim_handler(id, UINT_DATA,&handler, &raw_msg)) 
    {
        return -ENODEV;
    }

    // Читаем данные
    const uint8_t *msg = (const uint8_t *)raw_msg;
    *_val = msg[handler->system_index];

    // Освобождаем канал
    zbus_chan_finish(handler->channel);
    return 0;

}


int bus_get_u32(SYSTEM_BUS_ID id, uint32_t * _val)
{
    const struct system_bus_handler *handler;
    void *raw_msg;

    if (_val == NULL) 
    {
        return -EINVAL;
    }

    if (!_validate_and_claim_handler(id, UINT_DATA,&handler, &raw_msg)) 
    {
        return -ENODEV;
    }

    // Читаем данные
    const uint32_t *msg = (const uint32_t *)raw_msg;
    *_val = msg[handler->system_index];

    // Освобождаем канал
    zbus_chan_finish(handler->channel);
    return 0;
                   
}

int bus_get_real(SYSTEM_BUS_ID id, float * _val)
{
    if (_val == NULL) 
    {
        return -EINVAL;
    }

    const struct system_bus_handler *handler;
    void *raw_msg;

    if (!_validate_and_claim_handler(id, FLOAT_DATA,&handler, &raw_msg)) 
    {
        return -ENODEV;
    }

    // Читаем данные
    const float *msg = (const float *)raw_msg;
    *_val = msg[handler->system_index];

    // Освобождаем канал
    zbus_chan_finish(handler->channel);
    return 0;

}

int bus_set_u8(SYSTEM_BUS_ID id, bool _val, bool notifycation)
{
    const struct system_bus_handler *handler;
    void *raw_msg;

    if (!_validate_and_claim_handler(id, UINT_DATA,&handler, &raw_msg)) {
        return -ENODEV;
    }

    uint8_t *msg = (uint8_t *)raw_msg;
    msg[handler->system_index] = _val;

    // Освобождаем канал и уведомляем подписчиков Zbus
    zbus_chan_finish(handler->channel);
    if (notifycation)
    {
        zbus_chan_notify(handler->channel, K_NO_WAIT);
    }

    return 0;

}


int bus_set_u32(SYSTEM_BUS_ID id, uint32_t _val, bool notifycation)
{

    const struct system_bus_handler *handler;
    void *raw_msg;

    if (!_validate_and_claim_handler(id, UINT_DATA,&handler, &raw_msg)) {
        return -ENODEV;
    }

    uint32_t *msg = (uint32_t *)raw_msg;
    msg[handler->system_index] = _val;

    // Освобождаем канал и уведомляем подписчиков Zbus
    zbus_chan_finish(handler->channel);
    if (notifycation)
    {
        zbus_chan_notify(handler->channel, K_NO_WAIT);
    }

    return 0;
}

int bus_set_bool(SYSTEM_BUS_ID id, bool _val, bool notifycation)
{
    const struct system_bus_handler *handler;
    void *raw_msg;

    if (!_validate_and_claim_handler(id, BOOL_DATA,&handler, &raw_msg)) {
        return -ENODEV;
    }

    bool *msg = (bool *)raw_msg;
    msg[handler->system_index] = _val;

    // Освобождаем канал и уведомляем подписчиков Zbus
    zbus_chan_finish(handler->channel);
    if (notifycation)
    {
        zbus_chan_notify(handler->channel, K_NO_WAIT);
    }
    return 0;

}

int bus_set_float(SYSTEM_BUS_ID id, float _val, bool notifycation)
{

 

    return 0;
}

/**
 * @brief Установить (в единицу) конкретный бит (0..31) по системному ID
 */
int bus_set_bit(SYSTEM_BUS_ID id, uint8_t bit_index)
{
    if (bit_index > 31) {
        return -EINVAL;
    }

    uint32_t val = 0;
    int ret = bus_get_u32(id, &val);
    if (ret < 0) {
        return ret; // Возвращает -ENODEV или -EINVAL, если ID не валиден
    }

    // Устанавливаем бит в 1
    val |= (1U << bit_index);

    // Записываем обратно и уведомляем подписчиков Zbus
    return bus_set_u32(id, val, true);
}

/**
 * @brief Сбросить (в ноль) конкретный бит (0..31) по системному ID
 */
int bus_clear_bit(SYSTEM_BUS_ID id, uint8_t bit_index)
{
    if (bit_index > 31) {
        return -EINVAL;
    }

    uint32_t val = 0;
    int ret = bus_get_u32(id, &val);
    if (ret < 0) {
        return ret;
    }

    // Сбрасываем бит в 0
    val &= ~(1U << bit_index);

    // Записываем обратно и уведомляем подписчиков Zbus
    return bus_set_u32(id, val, true);
}


/**
 * @brief Установить (в единицу) биты по маске для указанного системного ID
 * 
 * @param id   Идентификатор системной шины
 * @param mask Маска устанавливаемых бит (биты, равные 1, будут установлены в 1)
 * @return 0 в случае успеха, либо отрицательный код ошибки (-EINVAL, -ENODEV)
 */
int bus_set_mask(SYSTEM_BUS_ID id, uint32_t mask)
{
    uint32_t val = 0;
    int ret = bus_get_u32(id, &val);
    if (ret < 0) {
        return ret; // Возвращает -ENODEV или -EINVAL, если ID не валиден
    }

    // Устанавливаем биты по маске в 1
    val |= mask;

    // Записываем обратно и уведомляем подписчиков Zbus
    return bus_set_u32(id, val, true);
}



/**
 * @brief Сбросить (в ноль) биты по маске для указанного системного ID
 * 
 * @param id   Идентификатор системной шины
 * @param mask Маска сбрасываемых бит (биты, равные 1, будут сброшены в 0)
 * @return 0 в случае успеха, либо отрицательный код ошибки (-EINVAL, -ENODEV)
 */
int bus_clear_mask(SYSTEM_BUS_ID id, uint32_t mask)
{
    uint32_t val = 0;
    int ret = bus_get_u32(id, &val);
    if (ret < 0) {
        return ret;
    }

    // Сбрасываем биты по маске в 0
    val &= ~mask;

    // Записываем обратно и уведомляем подписчиков Zbus
    return bus_set_u32(id, val, true);
}

/**
 * @brief     Чтение состояния конкретного бита из регистра системной шины
 * 
 * @param     id        - Идентификатор регистра шины (SYSTEM_BUS_ID)
 * @param     bit_index - Индекс бита (от 0 до 31)
 * @param[out] bit_val   - Указатель для записи состояния бита (true/false)
 * 
 * @return    int       - 0 при успехе, отрицательный код ошибки при сбое
 */
int bus_get_bit(SYSTEM_BUS_ID id, uint8_t bit_index, bool *bit_val)
{
    if (bit_index > 31 || bit_val == NULL) {
        return -EINVAL;
    }

    uint32_t val = 0;
    int ret = bus_get_u32(id, &val);
    if (ret < 0) {
        return ret;
    }

    // Извлекаем состояние бита (0 или 1) и записываем в результат
    *bit_val = (val & (1U << bit_index)) != 0;

    return 0;
}
/**
 * @brief Безопасно установить бит в 1, если он еще не был установлен
 */
int bus_set_bit_if_needed(SYSTEM_BUS_ID id, uint8_t bit_index)
{
    if (bit_index > 31) {
        return -EINVAL;
    }

    uint32_t val = 0;
    int ret = bus_get_u32(id, &val);
    if (ret < 0) {
        return ret;
    }

    // Проверяем, установлен ли бит уже в 1
    bool is_already_set = (val & (1U << bit_index)) != 0;
    if (is_already_set) {
        return 0; // Бит уже в нужном состоянии, ничего не делаем (экономим трафик Zbus)
    }

    // Устанавливаем бит в 1 и обновляем через сеттер
    val |= (1U << bit_index);
    return bus_set_u32(id, val, true);
}

/**
 * @brief Безопасно сбросить бит в 0, если он еще не был сброшен
 */
int bus_clear_bit_if_needed(SYSTEM_BUS_ID id, uint8_t bit_index)
{
    if (bit_index > 31) {
        return -EINVAL;
    }

    uint32_t val = 0;
    int ret = bus_get_u32(id, &val);
    if (ret < 0) {
        return ret;
    }

    // Проверяем, сброшен ли бит уже в 0
    bool is_already_cleared = (val & (1U << bit_index)) == 0;
    if (is_already_cleared) {
        return 0; // Бит уже 0, ничего не делаем
    }

    // Сбрасываем бит в 0 и обновляем через сеттер
    val &= ~(1U << bit_index);
    return bus_set_u32(id, val, true);
}
 





int server_get_real_fast(SYSTEM_BUS_ID id, float * _val)
{      
    // Проверяем что декспритор канала существует и канал нужного типа
    const struct system_bus_handler *handler = cache[id];
        
    // Захватываем данные канала Zbus с таймаутом
    if (zbus_chan_claim(handler->channel, K_MSEC(1)) != 0) 
    {
        return false;
    }
    
    const float *msg = zbus_chan_msg(handler->channel);    

    // Читаем данные
 
    *_val = msg[handler->system_index];

    // Освобождаем канал
    zbus_chan_finish(handler->channel);
    return 0;
}

SYS_INIT(system_bus_cache_init, SERVER_INIT_LEVEL, SERVER_INIT_PRIOR );


// Добавляем слушателя к каналу динамически в рантайме
// Требует включенного CONFIG_ZBUS_RUNTIME_OBSERVERS=y в prj.conf
int bus_listener_attach(const struct zbus_observer *listener, SYSTEM_BUS_ID id)
{
    const struct system_bus_handler *handler = _get_valid_handler(id);
    if (false
        || handler == NULL 
        || handler->channel == NULL 
        || listener == NULL
    ) 
    {
        return -EINVAL;
    }
    return zbus_chan_add_obs(handler->channel, listener, K_NO_WAIT);
}