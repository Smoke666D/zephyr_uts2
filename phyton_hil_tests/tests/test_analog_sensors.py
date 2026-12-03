import time
import pytest

def parse_two_floats(resp_str: str):
    """Парсер строки с двумя числами с плавающей точкой (например '12.105, 0.354')"""
    if not resp_str:
        return None
    for line in resp_str.splitlines():
        line_clean = line.strip()
        if "SENS:" in line_clean.upper():
            continue
        # Заменяем запятые на пробелы и разбиваем на слова
        parts = line_clean.replace(",", " ").split()
        try:
            nums = [float(p) for p in parts]
            if len(nums) == 2:
                return nums[0], nums[1]
        except ValueError:
            continue
    return None


class TestAnalogSensors:

    def test_ntc_resistor_and_voltage_sweep(self, bench, target):
        debug = getattr(target, 'debug', False)

        print("\n" + "=" * 75)
        print("  [ТЕСТ] Проверка аналоговых входов (ENV_VDOUT1 и NTC)")
        print("=" * 75)

        # -------------------------------------------------------------
        # ШАГ 1: Исходное состояние (SOUR:RES 2, 0)
        # -------------------------------------------------------------
        print("\n[ШАГ 1] Установка исходного состояния (SOUR:RES 2, 0)...")
        bench.send("SOUR:RES 2, 0")
        time.sleep(0.7)

        init_volt_str = bench.query("SENS:VOLT? ENV_VDOUT1, NTC")
        print(f"  -> Исходный ответ вольтметра стенда: '{init_volt_str}'")

        try:
            init_v1, init_v2 = [float(v.strip()) for v in init_volt_str.split(",")]
        except Exception as e:
            pytest.fail(f"Не удалось распарсить исходные напряжения со стенда '{init_volt_str}': {e}")

        print(f"  -> Начальный ENV_VDOUT1 = {init_v1:.3f} В (должно быть > 12.0 В)")
        print(f"  -> Начальный NTC        = {init_v2:.3f} В (должно быть < 0.1 В)")

        assert init_v1 > 12.0, f"ENV_VDOUT1 вне нормы: {init_v1:.3f} В (ожидалось > 12 В)"
        assert init_v2 < 0.1, f"NTC вне нормы в исходном состоянии: {init_v2:.3f} В (ожидалось < 0.1 В)"

        # -------------------------------------------------------------
        # ШАГ 2: Цикл шагов сопротивления (0 .. 255)
        # -------------------------------------------------------------
        steps = [0, 55, 110, 165, 220, 255]
        
        dev_ch1_list = []  # Отклонения для ENV_VDOUT1
        dev_ch2_list = []  # Отклонения для NTC

        print("\n[ШАГ 2] Прогон шагов сопротивления и замер отклонений:")
        print("-" * 75)
        print(f" {'RES 2':<7} | {'Стенд VDOUT1':<12} | {'DUT CH1':<10} | {'Стенд NTC':<10} | {'DUT NTC':<10}")
        print("-" * 75)

        for val in steps:
            # 1. Установка сопротивления на стенде
            bench.send(f"SOUR:RES 2, {val}")
            time.sleep(0.8)

            # 2. Запрос эталонных значений со стенда
            bench_resp = bench.query("SENS:VOLT? ENV_VDOUT1, NTC")
            try:
                v_bench_vdout1, v_bench_ntc = [float(v.strip()) for v in bench_resp.split(",")]
            except Exception as e:
                pytest.fail(f"Ошибка чтения эталонов со стенда на шаге RES={val}: '{bench_resp}' ({e})")

            # 3. Чтение значений с тестируемого узла по RTT
            target.read_output()
            target.send_cmd("SENS:VOLTAGE?")
            
            start_t = time.time()
            rtt_resp = ""
            while time.time() - start_t < 1.0:
                time.sleep(0.03)
                chunk = target.read_output()
                if chunk:
                    rtt_resp += chunk
                    if "," in rtt_resp or len(rtt_resp.split()) >= 2:
                        break

            parsed_dut = parse_two_floats(rtt_resp)
            assert parsed_dut is not None, f"Не удалось распарсить ответ DUT на 'SENS:VOLTAGE?': '{rtt_resp}'"
            v_dut_ch1, v_dut_ch2 = parsed_dut

            # 4. Вычисление абсолютных отклонений
            dev_ch1 = abs(v_dut_ch1 - v_bench_vdout1)
            dev_ch2 = abs(v_dut_ch2 - v_bench_ntc)

            dev_ch1_list.append(dev_ch1)
            dev_ch2_list.append(dev_ch2)

            print(f" {val:<7} | {v_bench_vdout1:<12.3f} | {v_dut_ch1:<10.3f} | {v_bench_ntc:<10.3f} | {v_dut_ch2:<10.3f}")

            # 5. Проверка допусков на каждом шаге
            assert dev_ch1 <= 0.5, (
                f"[FAIL CH1] На шаге RES={val} отклонение CH1 ({dev_ch1:.3f}В) > 0.5В! "
                f"(Стенд: {v_bench_vdout1:.3f}В, DUT: {v_dut_ch1:.3f}В)"
            )
            assert dev_ch2 <= 0.1, (
                f"[FAIL NTC] На шаге RES={val} отклонение NTC ({dev_ch2:.3f}В) > 0.1В! "
                f"(Стенд: {v_bench_ntc:.3f}В, DUT: {v_dut_ch2:.3f}В)"
            )

        # -------------------------------------------------------------
        # ШАГ 3: Расчет статистических отклонений
        # -------------------------------------------------------------
        avg_dev1 = sum(dev_ch1_list) / len(dev_ch1_list)
        max_dev1 = max(dev_ch1_list)

        avg_dev2 = sum(dev_ch2_list) / len(dev_ch2_list)
        max_dev2 = max(dev_ch2_list)

        print("-" * 75)
        print("\n[ИТОГОВАЯ СТАТИСТИКА ОТКЛОНЕНИЙ]:")
        print(f"  Канал 1 (ENV_VDOUT1, допуск 0.5В):")
        print(f"    -> Среднее отклонение   = {avg_dev1:.4f} В")
        print(f"    -> Максимальное         = {max_dev1:.4f} В")
        print(f"  Канал 2 (NTC, допуск 0.1В):")
        print(f"    -> Среднее отклонение   = {avg_dev2:.4f} В")
        print(f"    -> Максимальное         = {max_dev2:.4f} В")
        print("=" * 75 + "\n")