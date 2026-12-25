"""Read-only, version-pinned export of L67, L69, L70 and L72 snapshots."""
import re
import struct
import sys
import time
from datetime import datetime
from pathlib import Path

import roadlog67
import roadlog69
import roadlog70

NA = roadlog69.NA
IDENTITIES = ((72, 8), (72, 6), (73, 8), (73, 6), (74, 8), (74, 6), (75, 8), (75, 6), (76, 8), (76, 6), (77, 8), (77, 6), (78, 8), (78, 6), (79, 8), (79, 6))
EVENTS = {1: '行驶中暂缓休眠', 2: '复核确认休眠或锁车', 3: '复核解除',
          4: '普通停车状态触发休眠或锁车', 5: '复核未确定', 6: '行车缺挡位零速保护',
          7: '定时熄屏', 8: '恢复在线'}
FLAGS = {1: '行驶保护', 2: '当前有状态查询', 4: '重新连接', 8: '已确认P挡',
         16: '当前挂起取速', 32: '休眠消息', 64: '锁车消息', 128: '待机时钟', 256: '时钟预览'}
SLEEP = ('未知', '清醒', '休眠')
LOCK = ('已解锁', '已锁车', '车内锁定', '选择性解锁')
PRESENCE = ('未知', '不在场', '在场')


def parse(line):
    msg, _, crc = line.rstrip(b'\r\n').rpartition(b',')
    if not re.fullmatch(b'[0-9a-fA-F]{8}', crc) or roadlog67.fnv(msg) != int(crc, 16):
        return
    if not msg.startswith(b'L72,'):
        return
    _, tag, *items = msg.split(b',')
    if tag in (b'H', b'Z'):
        if len(items) != 7 or any(not item.isdigit() or len(item)>10 for item in items):
            return
        values = tuple(map(int, items))
        if not values[0] or max(values)>NA or values[2]>10:
            return
    elif tag == b'R' and len(items)==1 and re.fullmatch(b'[0-9a-fA-F]{128}', items[0]):
        raw = bytes.fromhex(items[0].decode('ascii'))
        values = struct.unpack('<16I', raw)
        if (values[0]!=7201 or not values[1] or not values[2] or values[4] not in EVENTS
                or values[5]>=len(roadlog70.STAGES) or (values[6]>127 and values[6]!=NA)
                or roadlog67.fnv(raw[:-4])!=values[15]):
            return
    else:
        return
    return tag, values


class Snapshot:
    """Require the complete ordered history. Earlier boots can have rows in the ring."""
    def __init__(self):
        self.previous = roadlog70.Snapshot()
        self.reset()

    def reset(self):
        self.previous.reset()
        self.triple = self.head = None
        self.rows = {}

    def add(self, line):
        if b'L72,' not in line:
            if any(prefix in line for prefix in (b'L67,', b'L69,', b'L70,')):
                if self.triple is not None:
                    self.reset()
                self.triple = self.previous.add(line)
            return
        item = parse(line)
        if self.triple is None or item is None:
            self.reset()
            return
        tag, v = item
        if tag == b'H':
            screen = self.triple[2][0]
            if self.head is not None or v[:2]!=screen[:2] or v[-1]!=screen[-1]:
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
            data = (*self.triple, (v, list(self.rows.values())))
            self.reset()
            return data


def label(values, code):
    if code==NA:
        return ''
    return values[code] if code<len(values) else f'未识别({code})'


def decode(row):
    _, seq, boot, ms, kind, stage, gear, raw_speed, trip, sleep, lock, presence, flags, age, detail, _ = row
    speed = roadlog70.signed(raw_speed)
    flag_names = '、'.join(name for mask, name in FLAGS.items() if flags&mask)
    count = '' if detail==NA else detail
    return [seq, boot, '' if trip in (0, NA) else trip, ms, kind, EVENTS[kind], stage, roadlog70.STAGES[stage],
            chr(gear) if gear in (80,82,78,68) else '', '' if speed==-9999 else speed,
            label(SLEEP,sleep), label(LOCK,lock), label(PRESENCE,presence), f'0x{flags:08X}', flag_names,
            '' if age==NA else age, '' if kind==7 else count, count if kind==7 else '']


def output(directory, quadruple):
    roadlog70.output(directory, quadruple[:3])
    header, rows = quadruple[3]
    boot, reset, count, errors, skipped, free, serial = header
    roadlog69.save(directory/'休眠原因.csv',
                   '顺序号 启动标记 路测号 开机ms 事件码 事件 阶段码 阶段 挡位 实际车速kmh '
                   '车辆休眠状态 车辆锁定状态 用户在场状态 状态位 状态 距最近行驶证据ms 复核次数 定时分钟数',
                   map(decode, rows))
    roadlog69.save(directory/'休眠原始数字.csv', ' '.join(f'w{i}' for i in range(16)), rows)
    roadlog69.save(directory/'休眠头.csv', '启动标记 启动原因码 记录数 存取错误 跳过数 NVS剩余条目 最新车速记录序号', [header])
    note = (f'休眠原因记录共 {count} 条，当前启动标记 {boot}，启动原因码 {reset}，对应最新记录号 {serial}。'
            f'存取错误 {errors}，跳过 {skipped}，NVS 剩余条目 {free}。\n'
            '沿用之前的行程、断连及屏幕记录。休眠原因单独保留最近最多 10 条，按启动标记和开机毫秒与屏幕事件对应。'
            '行驶中暂缓休眠表示保护已介入。确认是否有熄屏指令，请对照屏幕事件。空白表示无对应值。\n')
    if errors or skipped:
        note += '休眠原因有存取错误或跳过记录，数据可能不完整。\n'
    with (directory/'说明.txt').open('a', encoding='utf8') as f:
        f.write(note)
    print(note)
