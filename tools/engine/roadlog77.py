"""Read complete lab7.7 through lab7.9 power histories without issuing any USB commands."""
import re
import struct
import sys
import time
from datetime import datetime
from pathlib import Path

import roadlog67
import roadlog69
import roadlog72


IDENTITIES = ((77, 8), (77, 6), (78, 8), (78, 6), (79, 8), (79, 6))
LEGACY = {(v, pref) for v in range(72, 77) for pref in (8, 6)}
CAPACITY = 8
NA = roadlog69.NA
# esp_reset_reason_t, ESP-IDF 5.5.5, esp_system.h, in declaration order.
RESET = ('未确定', '上电', '外部复位', '软件重启', '程序异常', '中断看门狗', '任务看门狗',
         '其他看门狗', '深睡唤醒', '欠压复位', 'SDIO复位', 'USB复位', 'JTAG复位',
         'eFuse错误', '电源瞬变复位', 'CPU锁死')


def parse(line):
    msg, _, crc = line.rstrip(b'\r\n').rpartition(b',')
    if not msg.startswith(b'L77,') or not re.fullmatch(b'[0-9a-fA-F]{8}', crc):
        return
    if roadlog67.fnv(msg) != int(crc, 16):
        return
    _, tag, *items = msg.split(b',')
    if tag in (b'H', b'Z'):
        if len(items) != 7 or any(not n.isdigit() or len(n) > 10 for n in items):
            return
        values = tuple(map(int, items))
        if not values[0] or max(values) > NA or values[2] > CAPACITY:
            return
    elif tag == b'R' and len(items) == 1 and re.fullmatch(b'[0-9a-fA-F]{128}', items[0]):
        raw = bytes.fromhex(items[0].decode('ascii'))
        values = struct.unpack('<16I', raw)
        if (values[0] != 7701 or not values[1] or not values[2]
                or roadlog67.fnv(raw[:-4]) != values[15]):
            return
    else:
        return
    return tag, values


class Snapshot:
    """Commit only when all five sections belong to the same report."""
    def __init__(self):
        self.previous = roadlog72.Snapshot()
        self.reset()

    def reset(self):
        self.previous.reset()
        self.quad = self.head = None
        self.rows = {}

    def add(self, line):
        if b'L77,' not in line:
            if any(prefix in line for prefix in (b'L67,', b'L69,', b'L70,', b'L72,')):
                if self.quad is not None:
                    self.reset()
                self.quad = self.previous.add(line)
            return
        item = parse(line)
        if self.quad is None or item is None:
            self.reset()
            return
        tag, v = item
        if tag == b'H':
            sleep = self.quad[3][0]
            if self.head is not None or v[:2] != sleep[:2] or v[-1] != sleep[-1]:
                self.reset()
            else:
                self.head = v
        elif self.head is None:
            self.reset()
        elif tag == b'R':
            if (v[1] <= max(self.rows, default=0) or len(self.rows) >= self.head[2]
                    or (v[2] == self.head[0] and (v[4] & 255) != self.head[1])):
                self.reset()
            else:
                self.rows[v[1]] = v
        elif v != self.head or len(self.rows) != v[2]:
            self.reset()
        else:
            data = (*self.quad, (v, list(self.rows.values())))
            self.reset()
            return data


# AXP2101 REG20 and REG21 can retain multiple flags. Preserve raw status
# bytes and distinguish missing (0xff) from a successful read with no flags.
ON = ('PWRON低电平', 'IRQ拉低', 'VBUS接入且有效', '充电达到启动电压', '电池接入且有效', 'EN高电平')
OFF = ('PWRON关机电平', '软件关机', 'EN低电平', 'VSYS欠压', 'VBUS过压',
       'DCDC欠压', 'DCDC过压', '芯片过热')
FLAGS = ('有过有效输入', '检测到电池', '出现限流', '出现热调节', '进入过路测',
         'USB连接过主机', '有有效电压采样', '供电异常后恢复')


def flags(value, names):
    return '、'.join(name for bit, name in enumerate(names) if value & (1 << bit))


def register(value):
    return '' if value == 255 else f'0x{value:02X}'


def source(value, names):
    if value == 255:
        return ''
    return flags(value, names) or ('未置位' if not value else '未识别')


def input_good(value):
    return '' if value == 255 else '有效' if value & 0x20 else '未就绪'


def decode(row):
    (_, seq, boot, ms, reason, state, vbus, vsys, vbat, bus_ms, sys_ms, fault_ms,
     samples, problems, lows, _) = row
    reset, on, off, irq = reason.to_bytes(4, 'little')
    first, last, last1, seen = state.to_bytes(4, 'little')
    volts = [v if v != 65535 else '' for pair in (vbus, vsys, vbat) for v in (pair & 65535, pair >> 16)]
    times = [t if t != NA else '' for t in (bus_ms, sys_ms, fault_ms)]
    return [seq, boot, ms, reset, RESET[reset] if reset < len(RESET) else '未识别',
            source(on, ON), source(off, OFF), *volts, *times, samples, problems & 65535,
            problems >> 16, lows & 65535, lows >> 16, flags(seen, FLAGS),
            input_good(first), input_good(last), register(on), register(off), register(irq), register(first), register(last), register(last1),
            f'0x{seen:02X}']


def output(directory, snapshot):
    base, diag, screen, sleep, (header, rows) = snapshot
    roadlog72.output(directory, (base, diag, screen, sleep))
    boot, reset, count, errors, skipped, free, serial = header
    roadlog69.save(directory/'供电与重启.csv',
                   '顺序号 启动标记 最后更新开机ms 启动原因码 ESP复位原因 电源芯片开机标志 电源芯片关机标志 '
                   '最近VBUS_mV 最低VBUS_mV 最近VSYS_mV 最低VSYS_mV 最近VBAT_mV 最低VBAT_mV '
                   '最低VBUS开机ms 最低VSYS开机ms 首次输入异常开机ms 有效采样数 输入由好转坏次数 '
                   'I2C或ADC无效次数 VBUS低于4500mV区间数 VSYS低于3400mV区间数 累计标志 '
                   '首次VBUS状态 最近VBUS状态 开机源0x20 关机源0x21 初始中断0x49 首次状态0x00 最近状态0x00 最近状态0x01 累计标志位',
                   map(decode, rows))
    roadlog69.save(directory/'供电原始数字.csv', ' '.join(f'w{i}' for i in range(16)), rows)
    roadlog69.save(directory/'供电头.csv',
                   '启动标记 启动原因码 记录数 存取错误 跳过数 NVS剩余条目 最新车速记录序号', [header])
    note = (f'供电记录共 {count} 条，当前启动标记 {boot}，启动原因码 {reset}，'
            f'最新车速记录序号 {serial}。存取错误 {errors}，跳过 {skipped}，NVS 剩余条目 {free}。\n'
            '每次开机汇总一条，最多保留 8 条。当前启动行会随采样更新，历史行只反映最后一次保存时的状态。'
            '开机毫秒只能在相同启动标记内比较，可与屏幕、休眠和重连记录对应。\n'
            'VBUS 是输入电压，VSYS 是系统电压，VBAT 是电池电压。电压和时刻空白表示未测得。'
            '首次输入异常记录输入由好转坏，或已使用的 VBUS 低于 4500 mV。'
            'VBUS 和 VSYS 的观察线分别为 4500 mV 和 3400 mV，恢复线分别为 4600 mV 和 3500 mV。'
            '低于观察线的区间数不能当作掉电次数或保护动作次数。\n'
            'ESP 复位原因与电源芯片标志分开记录。完全掉电可能只记录上电，芯片寄存器可能清空或保留旧标志。'
            '短暂电压跌落可能发生在采样或保存间隔内，无法单凭记录判定黑屏或掉电原因。\n'
            '存取错误包括存储异常，跳过数包括丢弃和写入受限。\n')
    if errors or skipped:
        note += '本次存在存取错误或跳过记录，供电历史可能不完整。\n'
    with (directory/'说明.txt').open('a', encoding='utf8') as f:
        f.write(note)
    print(note)
