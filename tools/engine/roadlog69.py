"""Read paired L67 and L69 snapshots passively from the selected USB device."""
import csv
import re
import struct
import sys
import time
from datetime import datetime
from pathlib import Path

import roadlog67 as legacy

NA = 0xffffffff
STATES = ('仅故障现场，恢复情况待查', '已收到有效车速', '15秒快照时仍未恢复', '手动操作中断')


def parse(line):
    """Accept one complete framed history line, including both checksums for R."""
    msg, _, checksum = line.rstrip(b'\r\n').rpartition(b',')
    if not re.fullmatch(b'[0-9a-fA-F]{8}', checksum) or legacy.fnv(msg) != int(checksum, 16):
        return
    if msg.count(b',') < 2:
        return
    prefix, tag, *items = msg.split(b',')
    if prefix not in (b'L67', b'L69'):
        return
    old = prefix == b'L67'
    if tag in (b'H', b'Z'):
        if len(items) != (5 if old else 7) or any(not x.isdigit() or len(x)>10 for x in items):
            return
        values = tuple(map(int, items))
        if max(values)>NA or values[2] > (32 if old else 8):
            return
    elif tag == b'R' and len(items)==1:
        if len(items[0]) != (216 if old else 480) or not re.fullmatch(b'[0-9a-fA-F]+', items[0]):
            return
        if old:
            row = legacy.parse(line)
            if row is None:
                return
            values = row[1]
        else:
            raw = bytes.fromhex(items[0].decode('ascii'))
            values = struct.unpack('<60I', raw)
            if (values[0]!=6901 or not values[1]>=values[2]>0 or values[6]>=len(STATES)
                    or values[19]>9 or legacy.fnv(raw[:-4])!=values[-1]):
                return
    else:
        return
    return prefix, tag, values


class Snapshot:
    def __init__(self):
        self.reset()

    def reset(self):
        self.head = None
        self.rows = {}
        self.base = None

    def add(self, line):
        if b'L67,' not in line and b'L69,' not in line:
            return
        item = parse(line)
        if not item:
            self.reset()
            return
        prefix, tag, v = item
        old = prefix == b'L67'
        if old and tag == b'H':
            self.reset()
            self.head = v
            return
        if not old and tag == b'H':
            if self.base and self.head is None and self.base[0][1] == v[-1]:
                self.head = v
            else:
                self.reset()
            return
        if not self.head or old != (self.base is None):
            self.reset()
            return
        if tag == b'R':
            key = v[1] if old else (v[1], v[3])
            if key in self.rows or len(self.rows)>=self.head[2]:
                self.reset()
            else:
                self.rows[key] = v
            return
        if v!=self.head or len(self.rows)!=v[2] or (old and max(self.rows, default=0)!=v[1]):
            self.reset()
            return
        snapshot = v, [self.rows[key] for key in sorted(self.rows)] if old else list(self.rows.values())
        if old:
            self.base, self.head, self.rows = snapshot, None, {}
        else:
            result = self.base, snapshot
            self.reset()
            return result


def save(path, fields, rows):
    with path.open('x', encoding='utf-8-sig', newline='') as f:
        writer = csv.writer(f)
        writer.writerow(fields.split())
        writer.writerows(rows)


def output(directory, pair):
    base, (header, rows) = pair
    boot, reset, count, errors, skipped, free, serial = header
    windows, stages = [], []
    for r in rows:
        key = [r[1], r[2], r[3]]
        step, code = divmod(r[17], 65536)
        step_name = legacy.STEPS[step] if step<len(legacy.STEPS) else step
        stages.append(key + [r[4], r[5], STATES[r[6]], r[7],
                             *('' if x==NA else x for x in r[8:17]),
                             '' if r[17]==NA else step_name, '' if r[17]==NA else f'0x{code:04X}',
                             r[18], r[19], *r[56:59]])
        for index in range(r[19]):
            start, a, b, c = r[20+4*index:24+4*index]
            signal, samples, failures, units = struct.unpack('<bBBB', struct.pack('<I', a))
            windows.append(key + [index+1, start, -((r[5]-start)&NA),
                                  '' if signal==-128 else signal, samples, failures,
                                  units*1.25 if units else '', *b.to_bytes(4,'little'),
                                  c&4095, (c>>12)&1023, (c>>22)&31, c>>27])
    legacy.output(directory, base)
    common = '记录号 路测号 启动标记 '
    save(directory/'诊断窗口.csv', common +
         '序号 窗口起点开机ms 相对故障起点ms RSSI_dBm 新采样数 采样错误数 连接间隔ms '
         '写提交 写确认 收到分片 有效车速 最大循环间隔ms 控制器活动ms 蓝牙队列峰值 IMU队列峰值', windows)
    save(directory/'重连阶段.csv', common +
         '启动原因码 故障开机ms 恢复状态 扫描尝试数 首次扫描ms 最近扫描ms 请求连接ms 已连接ms 服务发现ms '
         '订阅完成ms GATT就绪ms 进入验证ms 有效车速ms 最近失败阶段 失败码 快照时刻ms 窗口数 '
         '内部剩余字节 栈最小剩余字节 开机后非广播丢弃数', stages)
    save(directory/'诊断原始数字.csv', ' '.join(f'w{i}' for i in range(60)), rows)
    save(directory/'诊断头.csv', '启动标记 启动原因码 记录数 存取错误 跳过数 NVS剩余条目 最新序号', [header])
    note = (f'连接诊断共 {count} 条，当前启动标记 {boot}，启动原因码 {reset}，对应最新序号 {serial}。'
            f'存取错误 {errors}，跳过 {skipped}，NVS 剩余条目 {free}。\n'
            '诊断单独保留最近最多 8 条。记录号和启动标记共同定位诊断，关联中断明细请核对记录号、路测号。'
            '旧版记录可能没有对应诊断。记录缺失或为空不能证明没有中断。\n'
            '重连耗时从故障起算，请求连接至验证取最近一次尝试。15 秒快照只说明当时的状态。空白表示未测得。\n'
            '故障前每窗 500 ms，最后一窗可能不足。RSSI 请结合新采样数看。活动时长含抢占，不能当作 CPU 占用率。'
            '收发计数上限 255，队列上限 31。\n')
    if errors or skipped:
        note += '有诊断存取错误或跳过记录，数据可能不完整。\n'
    with (directory/'说明.txt').open('a', encoding='utf8') as f:
        f.write(note)
    print(note)
