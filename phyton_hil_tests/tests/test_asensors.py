import time
import pytest

class TestAccelerometer:

    def test_accelerometer_axes_rtt(self, target):
        print("\n" + "=" * 65)
        print("  [ТЕСТ] Проверка показаний акселерометра (Segger RTT)")
        print("=" * 65)

        # -------------------------------------------------------------
        # ШАГ 1: Очистка старого буфера и отправка команды
        # -------------------------------------------------------------
        print("\n[ШАГ 1] Очистка старого буфера и отправка 'SENS:ACC?'...")
        old_stuff = target.read_output()
        if old_stuff.strip():
            print(f"  [ИНФО] Сброшены старые остатки из буфера RTT: '{old_stuff.strip()}'")

        target.send_cmd("SENS:ACC?")

        # -------------------------------------------------------------
        # ШАГ 2: Накопительное чтение RTT до 2.0 секунд
        # -------------------------------------------------------------
        print("\n[ШАГ 2] Ожидание ответа от устройства (таймаут 2.0 сек)...")
        start_time = time.time()
        raw_response = ""
        
        # Накопительный цикл: ждем до 2 секунд, пока в RTT не появятся данные с запятой
        while time.time() - start_time < 2.0:
            time.sleep(0.05)
            chunk = target.read_output()
            if chunk:
                raw_response += chunk
                if "," in raw_response:
                    break

        raw_response = raw_response.strip()
        print(f"  >>> Вычитанный лог RTT:\n'{raw_response}'\n  <<<")

        # Если буфер остался пустым — выводим детальную подсказку
        if not raw_response:
            print("\n" + "!" * 65)
            print("[ОШИБКА] РЕЗУЛЬТАТ RTT ПУСТОЙ!")
            print("  ПРИЧИНА 1: У вас запущен 'SEGGER RTT Viewer' или IDE (Keil/CubeIDE).")
            print("             Они вычитывают буфер первыми, и Python ничего не получает.")
            print("             -> ЗАКРОЙТЕ RTT Viewer / IDE и запустите тест заново.")
            print("  ПРИЧИНА 2: Прошивка микроконтроллера не обработала команду.")
            print("!" * 65 + "\n")
            pytest.fail("Буфер RTT пуст. Возможно, запущен сторонний RTT Viewer.")

        # Ищем строчку с данными (числа и запятые)
        response_line = ""
        for line in raw_response.splitlines():
            line_clean = line.strip()
            if "," in line_clean and any(c.isdigit() for c in line_clean):
                if "SENS:ACC?" not in line_clean:
                    response_line = line_clean
                    break

        if not response_line:
            lines = [l.strip() for l in raw_response.splitlines() if l.strip() and "SENS:ACC?" not in l]
            if lines:
                response_line = lines[-1]

        print(f"  -> Выделенная строка данных: '{response_line}'")

        # -------------------------------------------------------------
        # ШАГ 3: Парсинг координат X, Y, Z
        # -------------------------------------------------------------
        print("\n[ШАГ 3] Разбор координат X, Y, Z...")
        try:
            parts = [float(val.strip()) for val in response_line.split(",")]
            if len(parts) != 3:
                print(f"\n[ОШИБКА] Неверный формат! Получено элементов: {len(parts)} (ожидалось 3).")
                pytest.fail(f"Строка ответа имеет неверное число параметров: {response_line}")
            
            x, y, z = parts
            print(f"      X = {x:+.6f} m/s²")
            print(f"      Y = {y:+.6f} m/s²")
            print(f"      Z = {z:+.6f} m/s²")

        except ValueError as e:
            print(f"\n[ОШИБКА] Не удалось распарсить числа: {e}")
            pytest.fail(f"Ошибка парсинга чисел: {e}")

        # -------------------------------------------------------------
        # ШАГ 4: Проверка допусков
        # -------------------------------------------------------------
        print("\n[ШАГ 4] Проверка допусков (Плата перевернута):")

        x_ok = abs(x) < 1.0
        y_ok = abs(y) < 1.0
        z_ok = -10.5 < z < -8.5

        print(f"  [{'V' if x_ok else 'X'}] Ось X ({x:+.3f}) -> {'OK' if x_ok else 'FAIL (ожидалось < 1.0)'}")
        print(f"  [{'V' if y_ok else 'X'}] Ось Y ({y:+.3f}) -> {'OK' if y_ok else 'FAIL (ожидалось < 1.0)'}")
        print(f"  [{'V' if z_ok else 'X'}] Ось Z ({z:+.3f}) -> {'OK' if z_ok else 'FAIL (ожидалось в [-10.5, -8.5])'}")

        assert x_ok, f"Отклонение по оси X слишком велико: {x}"
        assert y_ok, f"Отклонение по оси Y слишком велико: {y}"
        assert z_ok, f"Значение по оси Z вне нормы: {z}"

        print("\n[УСПЕХ] Тест акселерометра полностью пройден!")
        print("=" * 65 + "\n")