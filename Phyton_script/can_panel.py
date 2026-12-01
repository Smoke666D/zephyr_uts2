import asyncio
import time
from nicegui import ui


def build_can_panel(ports_refs, can_logs_dict):
    """Строит блок из 3 интерфейсов CAN с отправкой CAN:TRAN и фоновым мониторингом CAN:RECE?"""
    shell_ref = ports_refs['shell']

    # Состояние мониторинга для каждого из 3 каналов
    monitoring_active = {1: False, 2: False, 3: False}
    # Блокировка порта, чтобы опрос CAN:RECE? и отправка CAN:TRAN не накладывались друг на друга
    scpi_lock = asyncio.Lock()

    ui.label('Интерфейсы CAN (1-3)').classes('text-sm font-bold text-sky-300 mt-3')

    async def query_single_can_rx(curr_shell, ch: int, timeout: float = 0.15) -> str:
        """Отправляет CAN:RECE? <ch> и возвращает строку ответа прибора"""
        curr_shell.reset_input_buffer()
        cmd_str = f'CAN:RECE? {ch}'
        curr_shell.write(f'{cmd_str}\r\n'.encode('utf-8'))

        start_t = time.time()
        accum = ''
        while time.time() - start_t < timeout:
            if curr_shell.in_waiting > 0:
                accum += curr_shell.read(curr_shell.in_waiting).decode(
                    'utf-8', errors='ignore'
                )
                if '\n' in accum:
                    lines = [l.strip() for l in accum.splitlines() if l.strip()]
                    filtered = [l for l in lines if 'CAN:RECE?' not in l.upper()]
                    if filtered:
                        return filtered[-1].strip().strip('"').strip("'")
            await asyncio.sleep(0.01)

        lines = [l.strip() for l in accum.splitlines() if l.strip()]
        filtered = [l for l in lines if 'CAN:RECE?' not in l.upper()]
        return filtered[-1].strip().strip('"').strip("'") if filtered else 'NONE'

    async def poll_can_rx_queues():
        """Раз в 300 мс опрашивает активные каналы CAN и вычитывает все пакеты из очереди до NONE"""
        if not any(monitoring_active.values()):
            return

        curr_shell = shell_ref.get('ser')
        if not curr_shell or not getattr(curr_shell, 'is_open', False):
            return

        if scpi_lock.locked():
            return

        async with scpi_lock:
            for ch in range(1, 4):
                if not monitoring_active.get(ch, False):
                    continue

                # Вычитываем все накопившиеся в k_msgq кадры (до 20 за один тик, пока не придет NONE)
                for _ in range(20):
                    try:
                        resp = await query_single_can_rx(curr_shell, ch)
                    except Exception as e:
                        print(f'[CAN{ch} RX ERROR]: {e}')
                        break

                    if not resp or resp.upper() == 'NONE' or 'ERROR' in resp.upper():
                        break

                    # Разбираем строку вида "0x123, 8, AA BB CC DD..."
                    parts = [p.strip() for p in resp.split(',', 2)]
                    if len(parts) == 3 and ch in can_logs_dict:
                        rx_id, rx_dlc, rx_data = parts
                        can_logs_dict[ch].push(
                            f'RX <- ID: {rx_id} | DLC: {rx_dlc} | DATA: {rx_data}'
                        )
                    elif ch in can_logs_dict:
                        can_logs_dict[ch].push(f'RX <- {resp}')

    # Фоновый таймер мониторинга входящих CAN-пакетов (каждые 300 мс)
    ui.timer(0.3, poll_can_rx_queues)

    for can_idx in range(1, 4):
        with ui.card().classes('bg-slate-800 p-2 w-full cursor-grab'):
            # Шапка карточки: название + чекбоксы включения и мониторинга
            with ui.row().classes('w-full justify-between items-center mb-1'):
                ui.label(f'CAN Интерфейс {can_idx}').classes(
                    'text-xs font-semibold text-yellow-300'
                )

                with ui.row().classes('items-center gap-4'):
                    def make_monitor_handler(c_idx):
                        def handler(e):
                            monitoring_active[c_idx] = bool(e.value)
                            state_txt = 'включен' if e.value else 'выключен'
                            ui.notify(f'[CAN{c_idx}] Мониторинг RX {state_txt}', type='info')

                        return handler

                    ui.checkbox(
                        'Мониторинг входящих пакетов',
                        value=False,
                        on_change=make_monitor_handler(can_idx),
                    ).props('dense').classes('text-sky-300 text-xs font-medium')

                    def make_can_stat_handler(c_idx):
                        async def handler(e):
                            state = 'ON' if e.value else 'OFF'
                            cmd = f'CAN:STAT {c_idx}, {state}\r\n'
                            curr_shell = shell_ref.get('ser')
                            if curr_shell and getattr(curr_shell, 'is_open', False):
                                async with scpi_lock:
                                    curr_shell.write(cmd.encode('utf-8'))
                                ui.notify(f'[CAN{c_idx}] SCPI: {cmd.strip()}', type='info')
                            else:
                                ui.notify('SCPI порт закрыт!', type='warning')

                        return handler

                    ui.checkbox(
                        'Контроллер включен',
                        value=False,
                        on_change=make_can_stat_handler(can_idx),
                    ).props('dense').classes('text-white text-xs font-medium')

            with ui.row().classes('w-full gap-2 items-center'):
                can_speed_data = ui.select(
                    options=['1000', '500', '250', '125'],
                    value='1000',
                    label='Скорость Data (кб/с)',
                ).props('dark outlined dense').classes('w-36 bg-slate-700 text-xs text-white rounded')
                can_speed_data.disable()

                def update_can_mode(e, ds=can_speed_data):
                    if e.value == 'CANFD':
                        ds.enable()
                    else:
                        ds.disable()
                        ds.set_value('1000')

                can_mode = ui.select(
                    options=['Classic', 'CANFD'],
                    value='Classic',
                    label='Режим',
                    on_change=update_can_mode,
                ).props('dark outlined dense').classes(
                    'w-28 bg-slate-700 text-xs text-white rounded'
                )

                can_speed_nom = ui.select(
                    options=['1000', '500', '250', '125'],
                    value='500',
                    label='Скорость (кб/с)',
                ).props('dark outlined dense').classes(
                    'w-32 bg-slate-700 text-xs text-white rounded'
                )

            with ui.row().classes('w-full justify-between items-center mt-1 mb-0.5'):
                ui.label('Входящие / исходящие сообщения:').classes('text-[10px] text-slate-400')

            can_log = ui.log(max_lines=50).classes(
                'w-full h-20 bg-slate-900 text-green-400 font-mono text-[11px] p-1 rounded'
            )
            can_log.push(f'CAN{can_idx} готов к работе...')
            can_logs_dict[can_idx] = can_log

            with ui.row().classes('w-full gap-2 items-center mt-1.5'):
                can_id_input = ui.input(placeholder='ID (HEX, напр. 123)').props(
                    'dark outlined dense input-class="text-xs font-mono"'
                ).classes('w-36 bg-slate-700 text-xs text-white rounded')

                can_data_input = ui.input(
                    placeholder='Данные HEX через пробел (например: 11 22 AA)'
                ).props('dark outlined dense input-class="text-xs font-mono"').classes(
                    'flex-1 bg-slate-700 text-xs text-white rounded'
                )

                async def send_can_msg(
                    c_idx=can_idx,
                    id_inp=can_id_input,
                    data_inp=can_data_input,
                    log=can_log,
                ):
                    cid_str = id_inp.value.strip()
                    cdata_str = data_inp.value.strip()
                    if not cid_str:
                        ui.notify(f'CAN{c_idx}: Укажите ID сообщения!', type='warning')
                        return

                    # Переводим HEX ID в десятичное uint32 для SCPI_ParamUInt32
                    try:
                        can_id_val = int(cid_str, 16)
                    except ValueError:
                        ui.notify(f'CAN{c_idx}: Некорректный HEX ID ({cid_str})!', type='negative')
                        return

                    # Формируем команду: CAN:TRAN <ch>, <id_uint32>, "<hex_bytes>"
                    cmd = f'CAN:TRAN {c_idx}, {can_id_val}, "{cdata_str}"\r\n'
                    curr_shell = shell_ref.get('ser')

                    if curr_shell and getattr(curr_shell, 'is_open', False):
                        async with scpi_lock:
                            curr_shell.write(cmd.encode('utf-8'))
                        log.push(f'TX -> ID: 0x{can_id_val:X} | DATA: {cdata_str.upper()}')
                    else:
                        ui.notify('SCPI порт закрыт! Невозможно отправить пакет', type='warning')

                can_id_input.on('keydown.enter', send_can_msg)
                can_data_input.on('keydown.enter', send_can_msg)
                ui.button('Отправить', on_click=send_can_msg).classes(
                    'bg-sky-600 hover:bg-sky-500 text-white text-xs py-1 px-3 font-bold rounded shadow'
                )