"""Passive, selected USB export of complete L67 / L69 / L70 snapshots."""
import re
import struct
import sys
import time
from datetime import datetime
from pathlib import Path

import roadlog67
import roadlog69

NA = roadlog69.NA
IDENTITIES = ((70, 8), (70, 6), (71, 8), (71, 6))
STAGES = ('未配置', '扫描', 'GATT连接', '卡片', '校验', '在线', '休眠', '重试',
          '未找到', '传输异常', '缺少密钥', '拒绝', '无数据', '存储', '无线', '已停止', '待机')
EVENTS = {1: '行车拦截短按', 2: '按键信号异常', 3: '手动熄屏', 4: '定时休眠',
          5: '按键唤醒', 6: '触摸唤醒', 7: '自动唤醒', 8: '面板命令异常',
          9: '异常后恢复', 10: '送屏超时', 11: '送屏恢复', 12: '绘制提交失败'}
FLAGS = {1: '行驶保护', 2: '界面休眠', 4: '手动熄屏', 8: '面板睡眠', 16: '时钟'}
BUTTON = {1: '正常', 2: '全FF', 3: '复读或ID不符', 4: '清位失败',
          5: '状态读取失败', 6: '其他'}


def parse(line):
    """Validate one screen message including the checksum inside each record."""
    msg, _, crc = line.rstrip(b'\r\n').rpartition(b',')
    if not re.fullmatch(b'[0-9a-fA-F]{8}', crc) or roadlog67.fnv(msg) != int(crc, 16):
        return
    if not msg.startswith(b'L70,'):
        return
    _, tag, *items = msg.split(b',')
    if tag in (b'H', b'Z'):
        if len(items) != 7 or any(not item.isdigit() or len(item)>10 for item in items):
            return
        values = tuple(map(int, items))
        if max(values)>NA or values[2]>12:
            return
    elif tag == b'R' and len(items)==1 and re.fullmatch(b'[0-9a-fA-F]{128}', items[0]):
        raw = bytes.fromhex(items[0].decode('ascii'))
        values = struct.unpack('<16I', raw)
        if (values[0]!=7001 or not values[1] or values[5]>=len(STAGES) or
                values[6]>127 or values[8]>100 or roadlog67.fnv(raw[:-4])!=values[15]):
            return
    else:
        return
    return tag, values


class Snapshot:
    """Accept one ordered triple. Ignore unrelated telemetry between history lines."""
    def __init__(self):
        self.previous = roadlog69.Snapshot()
        self.reset()

    def reset(self):
        self.previous.reset()
        self.pair = None
        self.head = None
        self.rows = {}

    def add(self, line):
        if b'L70,' not in line:
            if b'L67,' in line or b'L69,' in line:
                if self.pair is not None:
                    self.reset()
                self.pair = self.previous.add(line)
            return
        item = parse(line)
        if self.pair is None or item is None:
            self.reset()
            return
        tag, v = item
        if tag == b'H':
            diag = self.pair[1][0]
            if self.head is not None or v[:2]!=diag[:2] or v[-1]!=diag[-1]:
                self.reset()
            else:
                self.head = v
        elif not self.head:
            self.reset()
        elif tag == b'R':
            if v[1] in self.rows or len(self.rows)>=self.head[2]:
                self.reset()
            else:
                self.rows[v[1]] = v
        elif v!=self.head or len(self.rows)!=v[2]:
            self.reset()
        else:
            triple = (*self.pair, (v, list(self.rows.values())))
            self.reset()
            return triple


def signed(value):
    return value-(1<<32) if value >= (1<<31) else value


def decode(r):
    _, seq, boot, uptime, kind, stage, gear, raw_speed, light, flags, a, b, age, reset, trip, _ = r
    speed = signed(raw_speed)
    flag_names = '、'.join(name for mask, name in FLAGS.items() if flags&mask)
    button = ['', '', '', '', '']
    if kind in (1, 2, 3, 5):
        raw, again, chip, event = a.to_bytes(4, 'little')
        button = [f'0x{raw:02X}', f'0x{again:02X}', f'0x{chip:02X}', event, BUTTON.get(event, '未识别')]
    panel = [a, f'0x{b:08X}'] if kind == 8 else ['', '']
    return [seq, boot, trip or '', uptime, kind, EVENTS.get(kind, '未识别'), stage, STAGES[stage],
            chr(gear) if gear in b'PRND' else '', '' if speed == -9999 else speed, light,
            f'0x{flags:08X}', flag_names, a, b, '' if age == NA else age, reset, *button, *panel]


def output(directory, triple):
    roadlog69.output(directory, triple[:2])
    header, rows = triple[2]
    boot, reset, count, errors, skipped, free, serial = header
    roadlog69.save(directory/'屏幕事件.csv',
                   '顺序号 启动标记 路测号 开机ms 事件码 事件 阶段码 阶段 挡位 实际车速kmh 亮度百分比 '
                   '状态位 状态 详情A 详情B 距上次送屏完成ms 启动原因码 '
                   '按键原值 按键复读 芯片ID 按键事件码 按键状态 面板命令编号 面板错误码', map(decode, rows))
    roadlog69.save(directory/'屏幕原始数字.csv', ' '.join(f'w{i}' for i in range(16)), rows)
    roadlog69.save(directory/'屏幕头.csv', '启动标记 启动原因码 记录数 存取错误 跳过数 NVS剩余条目 最新车速记录序号', [header])
    note = (f'屏幕事件记录共 {count} 条，当前启动标记 {boot}，启动原因码 {reset}，对应最新记录号 {serial}。'
            f'存取错误 {errors}，跳过 {skipped}，NVS 剩余条目 {free}。\n'
            '沿用 lab6.9 断连诊断格式。屏幕事件独立保留最近最多 12 条。开机时间只在同一启动标记内可比较。'
            '路测号、速度或送屏时间未知时留空。软件送屏完成不能证明面板实际发光。\n')
    if errors or skipped:
        note += '屏幕事件有存取错误或跳过记录，数据可能不完整。\n'
    with (directory/'说明.txt').open('a', encoding='utf8') as f:
        f.write(note)
    print(note)
