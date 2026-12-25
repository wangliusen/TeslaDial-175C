"""Read-only USB transport. Explicit port selection, no serial number list."""
import argparse
import sys


def parse(buf):
    i=buf.rfind(b'TD1,')
    if i<0:return
    try:
        msg,crc=buf[i:].strip().rsplit(b',',1)
        if len(crc)!=8:return
        h=2166136261
        for b in msg:h=((h^b)*16777619)&0xffffffff
        if int(crc,16)!=h:return
        prefix,kind,*values=msg.decode('ascii').split(',')
        if kind not in ('Q','R','F','H','I','T','B') or len(values)!=9:return
        return [kind,*map(int,values)]
    except (ValueError,UnicodeError):return


def serial_open():
    parser = argparse.ArgumentParser(description="只读 TeslaDial 1.75C USB 串口")
    parser.add_argument("--port", required=True, help="圆表的 USB 串口路径或 COM 编号")
    name = parser.parse_args().port
    try:
        import serial
        from serial.tools.list_ports import comports
    except ImportError:
        raise SystemExit("请先安装 pyserial。")
    matches = [p for p in comports() if p.device == name and (p.vid, p.pid) == (0x303A, 0x1001)]
    if len(matches) != 1:
        raise SystemExit("指定端口没有匹配到 ESP32-S3 原生 USB 设备。请核对端口。")

    class ReadOnlySerial(serial.Serial):
        # macOS USB JTAG may reset the board when DTR and RTS change.
        def _update_dtr_state(self):
            pass

        def _update_rts_state(self):
            pass

        def write(self, *args, **kwargs):
            raise RuntimeError("只读采集")

    stream = ReadOnlySerial(port=None, baudrate=115200, timeout=.09,
                            exclusive=None if sys.platform=="win32" else True)
    stream.port = name
    stream.open()
    return stream
