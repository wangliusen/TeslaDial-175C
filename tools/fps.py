"""Read the lab8.6 USB stream without toggling DTR/RTS or logging vehicle data."""
import re
import time
from engine.collector import serial_open


def describe(line):
    if 'TD80 ' not in line:
        return
    fields = {key: int(value) for key, value in re.findall(r'(\w+)=(\d+)', line.rsplit('TD80 ', 1)[1])}
    keys = 'tick_x10 lcd_x10 render_us dma_us max_dma_us over16 te_us heap'.split()
    if not all(key in fields for key in keys):
        return
    ticks, lcd, render, dma, peak, slow, te, heap = (fields[key] for key in keys)
    panel = f'{1e6 / te:.1f} Hz' if te else '暂无'
    which=fields.get('idle',-1)
    tag=('光环','双轨','螺旋')[which]+' | ' if 0<=which<3 else ''
    return tag+(f'调度 {ticks/10:4.1f} Hz | 完成传屏 {lcd/10:4.1f} 帧/秒 | 屏幕 TE {panel} | '
            f'绘制 {render/1000:.2f} ms | 传屏 {dma/1000:.2f} ms（最大 {peak/1000:.2f}）| '
            f'绘制超时 {slow} 帧 | 内存最低 {heap/1024:.1f} KiB')


def main():
    with serial_open() as port:
        print('每两秒更新。静止画面会跳过传屏。用无信号视频或彩虹色测试连续更新，按 Ctrl+C 结束。')
        partial = b''
        last = time.monotonic()
        while True:
            block = port.read(port.in_waiting or 1)
            *lines, partial = (partial + block).split(b'\n')
            partial = partial[-512:]
            for line in lines:
                data = describe(line.decode('ascii', 'ignore'))
                if data:
                    print(data, flush=True)
                    last = time.monotonic()
            if time.monotonic() - last > 8:
                print('还没收到帧率信息，请检查 USB 连接和 lab8.6 版本。')
                last = time.monotonic()


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        print('\n已结束查看。')
    except OSError:
        raise SystemExit('无法读取圆表，请检查数据线和串口占用。')
