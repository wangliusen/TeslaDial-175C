"""Passive ALS89 status viewer. No serial writes, resets or vehicle logging."""
import re
import time
from engine.collector import serial_open

def describe(line):
    data = re.fullmatch(r'ALS89 lux10=(-?\d+) base=(\d+) manual=(\d+) panel=(-?\d+) errors=(\d+)',line.strip())
    if not data:
        return
    lux,base,manual,panel,errors=map(int,data.groups())
    if not (-1<=lux<=352316 and 0<=base<=100 and 1<=manual<=100 and (panel==-1 or 1<=panel<=100)):
        return
    actual=f'{panel}%' if panel>0 else '等待面板确认'
    if lux<0:
        return f'暂无有效光感读数，仍可上下滑动 | 屏幕 {actual} | 读取异常累计 {errors} 次'
    return f'估算 {lux/10:.1f} lx | 自动基准 {base}% | 上次手动 {manual}% | 屏幕 {actual} | 读取异常累计 {errors} 次'

def main():
    with serial_open() as port:
        print('约每两秒更新一次，可遮住表壳挂绳孔后再松开。按 Ctrl+C 退出。')
        partial=b''
        last=time.monotonic()
        while time.monotonic()-last<10:
            *lines,partial=(partial+port.read(port.in_waiting or 1)).split(b'\n')
            partial=partial[-512:]
            for line in lines:
                result=describe(line.decode('ascii','ignore'))
                if result:
                    print(result,flush=True)
                    last=time.monotonic()
        raise SystemExit('未收到光感记录，请确认圆表正在运行 lab8.9。')

if __name__=='__main__':
    try:main()
    except KeyboardInterrupt:print('已停止读取。')
    except OSError as e:raise SystemExit(str(e))
