import time
import allure
import pytest

@allure.feature("Discrete Outputs & Feedback Tests")
@allure.story("Full Verification of OD Outputs and ADC Feedbacks (Fully Batched)")
class TestDiscreteOutputs:

    @pytest.fixture(autouse=True)
    def setup_teardown_initial_state(self, bench, target):
        """Сброс состояния стенда и DUT в исходное (пакетно)"""
        # Сброс выходов стенда в LOW одним пакетом
        bench.send("OUTP:DOUT 1, LOW; DOUT 2, LOW; DOUT 3, LOW; DOUT 4, LOW; DOUT 5, LOW;")
        bench.send("OUTP:DOUT 6, LOW; DOUT 7, LOW; DOUT 8, LOW; DOUT 9, LOW; DOUT 10, LOW; DOUT 11, LOW;")
        
        # Сброс всех OD выходов DUT в OFF одним пакетом по RTT
        target.send_cmd("CAN:STAT 1,OFF")
        target.send_cmd("CAN:STAT 2,OFF")
        target.send_cmd("CAN:STAT 3,OFF")
        
        time.sleep(0.1)
        target.send_cmd("OUTPut:OD OD7, OFF; OD OD8, OFF; OD OD9, OFF; OD OD10, OFF; OD OD11, OFF; OD LIN_BREAK, ON;")
        time.sleep(0.1)
        target.send_cmd("OUTPut:OD LIN_SLEEP, ON; OD CAN1_STB, ON; OD CAN2_STB, ON; OD CAN3_STB, ON;")
        yield
                
        bench.send("OUTP:DOUT 1, IN; DOUT 2, IN; DOUT 3, IN; DOUT 4, IN; DOUT 5, IN; DOUT 6, IN")                
        bench.send("OUTP:DOUT 7, IN; DOUT 8, IN; DOUT 9, IN; DOUT 10, IN; DOUT 11, IN; DOUT 12, IN") 
        bench.send("OUTP:DOUT 13, IN; DOUT 14, IN; DOUT 15, IN; DOUT 16, IN")           

    @allure.step("Шаг 1. Проверка исходного состояния (все LOW, все OFF)")
    def test_step1_baseline(self, bench, target):
        with allure.step("1.1 Пакетная установка всех выходов стенда в LOW, выключение DUT OD"):
            bench.send("OUTP:DOUT 1, LOW; DOUT 2, LOW; DOUT 3, LOW; DOUT 4, LOW; DOUT 5, LOW")
            target.send_cmd("OUTPut:OD OD1, OFF; OD OD2, OFF; OD OD3, OFF; OD OD4, OFF; OD OD5, OFF")
            time.sleep(0.05)

        with allure.step("1.2 Проверка общего тока утечки (SENS:CURR? BRD_HIGH < 1mA)"):
            curr_str = bench.query("SENS:CURR? BRD_HIGH")
            allure.attach(curr_str, name="Raw BRD_HIGH Current", attachment_type=allure.attachment_type.TEXT)
            current_ma = float(curr_str) * 1000.0
            assert current_ma < 1.0, f"Ток утечки слишком высокий: {current_ma:.3f} мА"

        with allure.step("1.3 Проверка фонового напряжения на входах AIN_AO (все < 1В)"):
            volt_str = bench.query("SENSe:VOLTage? AIN_AO1, AIN_AO2, AIN_AO3, AIN_AO4, AIN_AO5")
            allure.attach(volt_str, name="Raw AIN_AO Voltages", attachment_type=allure.attachment_type.TEXT)
            
            voltages = [float(v.strip()) for v in volt_str.split(",")]
            for idx, volt in enumerate(voltages, start=1):
                assert volt < 1.0, f"Канал AIN_AO{idx} имеет высокий фон: {volt} В"

    @allure.step("Шаг 2. Бегущая единица со стенда (проверка обратной связи AIN)")
    def test_step2_running_one_from_bench(self, bench):
        for active_channel in range(1, 12):
            with allure.step(f"2.1 Пакетная установка HIGH для канала {active_channel}, остальные LOW"):
                cmd_parts = []
                for i in range(1, 12):
                    state = "HIGH" if i == active_channel else "LOW"
                    cmd_parts.append(f"DOUT {i}, {state}")
                
                packet_cmd = "OUTP:" + "; ".join(cmd_parts)
                bench.send(packet_cmd)               
                time.sleep(0.02)                

            with allure.step(f"2.2 Проверка токов и напряжений для активного канала {active_channel}"):
                curr_str = bench.query("SENS:CURR? BRD_HIGH")
                current_ma = float(curr_str) * 1000.0
                if i < 6:
                    assert current_ma < 2.0, f"Ток на шаге канала {active_channel} превысил 2мА: {current_ma:.3f}мА"
                else:
                    assert current_ma < 3.0, f"Ток на шаге канала {active_channel} превысил 3мА: {current_ma:.3f}мА"
                
                volt_str = bench.query("SENSe:VOLTage? AIN_AO1, AIN_AO2, AIN_AO3, AIN_AO4, AIN_AO5, AIN_AO6, AIN_AO7, AIN_AO8, AIN_AO9, AIN_AO10, AIN_AO11 ")
                voltages = [float(v.strip()) for v in volt_str.split(",")]

                for idx, volt in enumerate(voltages, start=1):
                    if idx == active_channel:
                        assert volt > 11.0, f"На канале AIN_AO{idx} нет 11В (текущее: {volt}В)"
                    else:
                        assert volt < 2.0, f"На пассивном канале AIN_AO{idx} обнаружена наводка: {volt}В"

    @allure.step("Шаг 3. Проверка коммутации Open Drain со стороны DUT (поштучно через RTT)")
    def test_step3_dut_od_switching(self, bench, target):
        for ch in range(1, 12):
            with allure.step(f"3.1 Пакетная настройка стенда: линия {ch} в HIGH, остальные в LOW"):
                cmd_parts = []
                for i in range(1, 12):
                    state = "HIGH" if i == ch else "LOW"
                    cmd_parts.append(f"DOUT {i}, {state}")
                
                packet_cmd = "OUTP:" + "; ".join(cmd_parts)
                bench.send(packet_cmd)
                time.sleep(0.02)
                
                v_before = float(bench.query(f"SENSe:VOLTage? AIN_AO{ch}"))
                assert v_before > 11.0, f"Исходное напряжение на AIN_AO{ch} до включения DUT низкое: {v_before}В"

            with allure.step(f"3.2 Включение выхода DUT по RTT: OUTPut:OD OD{ch}, ON"):
                # Возвращаем точечную отправку конкретного канала на DUT, как было до этого
                target.send_cmd(f"OUTPut:OD OD{ch}, ON")
                time.sleep(0.05)

            with allure.step(f"3.3 Проверка просадки напряжения (< 1В) и роста тока (11-20 мА) для канала {ch}"):
                v_after = float(bench.query(f"SENSe:VOLTage? AIN_AO{ch}"))
                assert v_after < 1.0, f"Напряжение на AIN_AO{ch} не просело при включении OD: {v_after}В"

                curr_str = bench.query(f"SENS:CURR? BRD_HIGH")
                current_ma = float(curr_str) * 1000.0
                assert 11.0 <= current_ma <= 20.0, f"Ток нагрузки для канала {ch} вне диапазона 11-20 мА: {current_ma:.3f} мА"

            with allure.step(f"3.4 Выключение выхода DUT по RTT: OUTPut:OD OD{ch}, OFF"):
                target.send_cmd(f"OUTPut:OD OD{ch}, OFF")
                time.sleep(0.02)

                v_restored = float(bench.query(f"SENSe:VOLTage? AIN_AO{ch}"))
                assert v_restored > 11.0, f"Напряжение на AIN_AO{ch} не восстановилось после выключения OD: {v_restored}В"            
                
    @allure.step("Шаг 4. Тест силового выхода (OUT_P)")
    def test_step4_power_output_test(self, bench, target):
        try:
            with allure.step("4.1 Подготовка: IN-режим и включение OUT_P на DUT"):
                target.send_cmd("OUTPut:OD OD7, OFF; OD OD8, OFF; OD OD9, OFF; OD OD10, OFF; OD OD11, OFF; OD LIN_BREAK, ON;")
                target.send_cmd("OUTPut:OD OD1, OFF; OD OD2, OFF; OD OD3, OFF; OD OD4, OFF; OD OD5, OFF, OD OD6, OFF")
                bench.send("OUTP:DOUT 1, IN; DOUT 2, IN; DOUT 3, IN; DOUT 4, IN; DOUT 5, IN; DOUT 6, IN")                
                bench.send("OUTP:DOUT 7, IN; DOUT 8, IN; DOUT 9, IN; DOUT 10, IN; DOUT 11, IN; DOUT 12, IN") 
                bench.send("OUTP:DOUT 13, IN; DOUT 14, IN; DOUT 15, IN; DOUT 16, IN")   
                target.send_cmd("OUTPut:OD OUT_P, ON")
                time.sleep(0.3)

            with allure.step("4.2 Проверка напряжения (холостой ход) и утечки"):
                # Считываем напряжения
                v17 = float(bench.query("SENSe:VOLTage? AIN_AO17"))
                v18 = float(bench.query("SENSe:VOLTage? AIN_AO18"))
                # Считываем ток
                curr = float(bench.query("SENS:CURR? BRD_LOW"))
                
                assert v17 > 10.0, f"AIN_AO17: ожидалось > 10В, получено {v17:.3f}В"
                assert v18 > 10.0, f"AIN_AO18: ожидалось > 10В, получено {v18:.3f}В"
                assert curr < 0.002, f"Ток BRD_LOW: ожидалось < 2мА, получено {curr*1000:.3f}мА"

            with allure.step("4.3 Подача нагрузки (LOW) и проверка тока > 0.4А"):
                bench.send("OUTP:DOUT 17, LOW; DOUT 18, LOW")
                time.sleep(0.3)
                
                v17 = float(bench.query("SENSe:VOLTage? AIN_AO17"))
                v18 = float(bench.query("SENSe:VOLTage? AIN_AO18"))
                curr = float(bench.query("SENS:CURR? BRD_LOW"))
                
                assert v17 < 1.0, f"AIN_AO17: ожидалось < 1В под нагрузкой, получено {v17:.3f}В"
                assert v18 < 1.0, f"AIN_AO18: ожидалось < 1В под нагрузкой, получено {v18:.3f}В"
                assert curr > 0.4, f"Ток BRD_LOW: ожидалось > 0.4А, получено {curr:.3f}А"

        finally:
            # Этот блок выполнится гарантированно, даже если assert упадет
            with allure.step("4.4 Сброс состояния (Очистка)"):
                bench.send("OUTP:DOUT 17, IN; DOUT 18, IN")
                target.send_cmd("OUTPut:OD OUT_P, OFF")
                time.sleep(0.2)
                print("\n[CLEANUP] Силовой выход сброшен в безопасное состояние.")
