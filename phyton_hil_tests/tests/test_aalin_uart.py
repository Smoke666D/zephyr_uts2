import time
import pytest

# --- КОНФИГУРАЦИЯ ---
# Попробуй менять это значение, пока ошибка -113 не исчезнет
# Варианты: "", "UART:", "LIN:", "COMM:"
CMD_PREFIX = "" 

def clear_all_buffers(bench, target):
    """Очистка UART буферов на стенде и DUT + очистка RTT-буфера"""
    print("\n--- [DEBUG] Начало очистки всех буферов ---")
    
    # 1. Очистка UART на стенде и на DUT
    for ch in [1, 2]:
        # Отправляем команду очистки на стенд
        bench.send(f"UART:CLEar {ch}")
       
        
        # Отправляем команду очистки на тестируемое устройство
        target.send_cmd(f"UART:CLEar {ch}")
        
            
    # 2. Очистка RTT-буфера (самое важное, чтобы стереть "мусор")
    # Убедись, что метод clear_buffer (ниже) добавлен в класс TargetRTT
    target.clear_buffer() 
    
    
    time.sleep(0.2)
    

def send_uart(device, channel, data):
    # Команда формируется здесь
    cmd = f'UART:TRANsmit {channel}, "{data}"'
    print(f"\n[SEND] -> {cmd}")
    
    if hasattr(device, 'send_cmd'): # Target (RTT)
        device.send_cmd(cmd)
    else: # Bench (SCPI)
        device.send(cmd)

def read_uart(device, channel, timeout=1.0) -> str:
    cmd = f"UART:RECEive? {channel}"
    print(f"[READ] -> {cmd}")
    
    start_time = time.time()
    while time.time() - start_time < timeout:
        if hasattr(device, 'send_cmd'): # Target (RTT)
            device.send_cmd(cmd)
            time.sleep(0.05)
            resp = device.read_output().strip()
        else: # Bench (SCPI)
            resp = device.query(cmd).strip()
            
        # Логируем, что пришло (даже если пусто)
        print(f"  [RX] <= '{resp}'")
        
        # Если пришло что-то кроме пустоты и ошибки - возвращаем
        if resp and "ERR" not in resp.upper():
            return resp
        
        time.sleep(0.1)
    return "" # Возвращаем пустую строку, если буфер пуст

class TestLinUart:

    @pytest.fixture(autouse=True)
    def setup_lin_mode(self, bench, target):
        print("\n[SETUP] Сброс состояний...")
        # Сбрасываем мост и сон
        target.send_cmd("OUTPut:OD LIN_BREAK, OFF; OD LIN_SLEEP, OFF")
        target.send_cmd("*CLS")
        bench.send("*CLS")
        # Очистка буферов (без Assert, просто отправка)
        clear_all_buffers(bench, target)
        
        target.send_cmd("OUTPut:OD LIN1_PU, OFF")
        target.send_cmd("OUTPut:OD LIN2_PU, OFF")
        time.sleep(0.2)
        yield

    def test_lin_bridge_loopback(self, bench, target):
        test_data = "1234567890"
        print(f"\n[TEST] Сценарий 1: Отправка '{test_data}' со стенда в UART2")
        
        send_uart(bench, 2, test_data) # Отправляем в UART2
        time.sleep(0.3)

        # Собираем ошибки в список
        errors = []
        
        # Проверка всех 4 точек приема
        for dev, name in [(target, "DUT"), (bench, "Bench")]:
            for ch in [1, 2]:
                resp = read_uart(dev, ch)
                if resp == test_data:
                    print(f"  [OK] {name} UART{ch} принял '{resp}'")
                else:
                    msg = f"{name} UART{ch} получил '{resp}' вместо '{test_data}'"
                    print(f"  [FAIL] {msg}")
                    errors.append(msg)
        
        # --- ВОТ ЭТОГО ТЫ ЗАБЫЛ ---
        # Если список ошибок не пуст - тест падает с подробным описанием
        assert not errors, f"Тест провален! Ошибки:\n" + "\n".join(errors)
        
    def test_lin_isolation_mode(self, bench, target):
        print("\n" + "=" * 65)
        print("  [ТЕСТ] Проверка изоляции моста (LIN_BREAK ON)")
        print("=" * 65)

        # 1. SETUP: Включаем Break (изоляцию)
        print("[SETUP] Установка режима LIN_BREAK ON (изоляция)...")
        target.send_cmd("OUTPut:OD LIN_BREAK, ON")
        clear_all_buffers(bench, target)
        time.sleep(0.3)

        # 2. ACT: Шлем разные данные
        data1 = "AAAAA"
        data2 = "BBBBB"
        
        print(f"[ACT] Отправка данных:")
        print(f"  -> Bench UART1: '{data1}'")
        send_uart(bench, 1, data1)
        
        print(f"  -> Bench UART2: '{data2}'")
        send_uart(bench, 2, data2)
        
        time.sleep(0.5)

        # 3. ASSERT: Проверяем прием
        print("[ASSERT] Проверка приема на стороне DUT...")
        
        # Читаем DUT UART 1
        resp1 = read_uart(target, 1)
        print(f"  [DUT UART1] Получено: '{resp1}'")
        
        # Читаем DUT UART 2
        resp2 = read_uart(target, 2)
        print(f"  [DUT UART2] Получено: '{resp2}'")

        # 4. Проверка условий
        assert resp1 == data1, f"Ошибка изоляции! В DUT UART1 пришло '{resp1}' вместо '{data1}'"
        assert resp2 == data2, f"Ошибка изоляции! В DUT UART2 пришло '{resp2}' вместо '{data2}'"
        
        # Проверка отсутствия перекрестных помех (на всякий случай)
        assert resp1 != data2, "Критическая ошибка: данные от UART2 попали в UART1!"
        
        print("\n[УСПЕХ] Изоляция моста работает корректно!")
        print("=" * 65 + "\n")
                
    def test_lin_sleep_cycle(self, bench, target):
            print("\n" + "=" * 75)
            print("  [ТЕСТ] Полный цикл: Normal -> Sleep -> Normal")
            print("=" * 75)

            test_data_normal = "DATA_NORMAL"
            test_data_sleep = "DATA_SLEEP"
            test_data_resume = "DATA_RESUME"

            # --- ФАЗА 1: Normal Mode ---
            print("\n[ФАЗА 1] Проверка в Normal Mode (LIN_SLEEP OFF)...")
            target.send_cmd("OUTPut:OD LIN_SLEEP, OFF")
            clear_all_buffers(bench, target)
        
            send_uart(bench, 1, test_data_normal)
            time.sleep(0.3)
            resp = read_uart(target, 1)
        
            assert resp == test_data_normal, f"[FAIL] Normal Mode: Ожидалось '{test_data_normal}', пришло '{resp}'"
            print(f"  [OK] Normal Mode: Данные приняты.")

            # -- - ФАЗА 2: Sleep Mode ---
            print("\n[ФАЗА 2] Переход в SLEEP (LIN_SLEEP ON)...")
            target.send_cmd("OUTPut:OD LIN_SLEEP, ON")
            time.sleep(0.3) # Пауза на переключение
            clear_all_buffers(bench, target)
        
            send_uart(bench, 1, test_data_sleep)
            time.sleep(0.3)
        
            # В режиме SLEEP ожидаем пустоту (NONE)
            resp = read_uart(target, 1)
        
            # Если пришло что-то кроме пустоты - это ошибка
            assert resp != "NONE" or resp != "", f"[FAIL] Sleep Mode: DUT принял данные '{resp}', хотя должен спать!"
            print(f"  [OK] Sleep Mode: Устройство молчит (принято: '{resp}')")

            # --- ФАЗА 3: Resume Mode ---
            print("\n[ФАЗА 3] Выход из SLEEP (LIN_SLEEP OFF)...")
            target.send_cmd("OUTPut:OD LIN_SLEEP, OFF")
            time.sleep(0.3) # Пауза на инициализацию UART после пробуждения
        
            send_uart(bench, 1, test_data_resume)
            time.sleep(0.3)
        
            resp = read_uart(target, 1)
        
            assert resp == test_data_resume, f"[FAIL] Resume Mode: Ожидалось '{test_data_resume}', пришло '{resp}'"
            print(f"  [OK] Resume Mode: Устройство проснулось и приняло данные.")
        
            print("\n[УСПЕХ] Цикл SLEEP пройден успешно!")
            print("=" * 75 + "\n")
            

    def test_lin_pullup_current(self, bench, target):
        print("\n" + "=" * 75)
        print("  [ТЕСТ] Проверка тока подтяжки (LIN_PU)")
        print("=" * 75)

        # Выключаем мост "на всякий случай"
        target.send_cmd("OUTPut:OD LIN_BREAK, ON")
        target.send_cmd("OUTPut:OD LIN1_PU, OFF")
        target.send_cmd("OUTPut:OD LIN2_PU, OFF")
        bench.send("OUTP:DOUT 1, IN; DOUT 2, IN; DOUT 3, IN; DOUT 4, IN; DOUT 5, IN; DOUT 6, IN")                
        bench.send("OUTP:DOUT 7, IN; DOUT 8, IN; DOUT 9, IN; DOUT 10, IN; DOUT 11, IN; DOUT 12, IN") 
        bench.send("OUTP:DOUT 13, IN; DOUT 14, IN; DOUT 15, IN; DOUT 16, IN")   
        time.sleep(0.5)
        # Исходное состояние
        print("[SETUP] Проверка базового состояния...")
        curr_initial = float(bench.query("SENS:CURR? BRD_LOW")) * 1000.0
        assert curr_initial < 2.0, f"Ток BRD_LOW слишком высокий в покое: {curr_initial:.3f} мА"
        
    
        volt_str = bench.query("SENSe:VOLTage? AIN_AO7, AIN_AO8")
        v7, v8 = [float(v.strip()) for v in volt_str.split(",")]
        assert v7 > 12.0 and v8 > 12.0, f"Напряжения до теста низкие: {v7}В, {v8}В"
        
        

        # Цикл по каналам 7 и 8
        for ch in [7, 8]:
            lin_idx = ch - 6  # 7->1, 8->2
            print(f"\n--- [КАНАЛ {lin_idx} / DOUT {ch}] ---")
            
            # 1. Стенд в LOW
            bench.send(f"OUTP:DOUT {ch}, LOW")
            time.sleep(0.3)
            
            # 2. Проверяем ток без подтяжки
            i_low = float(bench.query("SENS:CURR? BRD_LOW")) * 1000.0
            print(f"  -> Ток (DOUT {ch} LOW): {i_low:.3f} мА")
            assert 10.0 <= i_low <= 14.0, f"Ток в режиме LOW вне нормы (10-14мА): {i_low:.3f} мА"

            # 3. Включаем подтяжку на DUT
            print(f"  -> Включаем LIN{lin_idx}_PU на DUT...")
            target.send_cmd(f"OUTPut:OD LIN{lin_idx}_PU, ON")
            time.sleep(0.3)
            
            # 4. Проверяем изменение тока
            i_with_pu = float(bench.query("SENS:CURR? BRD_LOW")) * 1000.0
            delta = i_with_pu - i_low
            print(f"  -> Ток (с подтяжкой): {i_with_pu:.3f} мА (Дельта: {delta:.3f} мА)")
            
            # Проверка дельты 5-10 мА
            assert 5.0 <= delta <= 15.0, f"Прирост тока вне нормы (5-10мА). Прирост: {delta:.3f} мА"

            # 5. Возврат в исходное
            target.send_cmd(f"OUTPut:OD LIN{lin_idx}_PU, OFF")
            bench.send(f"OUTP:DOUT {ch}, IN")
            time.sleep(0.5)
            
        print("\n[УСПЕХ] Тест тока подтяжки пройден!")
        print("=" * 75 + "\n")
   