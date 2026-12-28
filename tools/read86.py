"""Validate a complete diagnostic snapshot from a selected USB port. Read-only."""
import contextlib
import csv
from datetime import datetime
from pathlib import Path
import sys
import time

root=Path(__file__).resolve().parent
sys.path.insert(0,str(root/'engine'))
import collector,roadlog67,roadlog77

def energy(line):
    body,_,crc=line.rstrip().rpartition(b',')
    try:
        if len(crc)!=8 or roadlog67.fnv(body)!=int(crc,16): return
        if not body.startswith(b'L85,E,'): return
        values=tuple(map(int,body.split(b',')[2:]))
        if len(values)!=6 or not 0<values[1]<=values[0]<=0xffffffff: return
        if min(values[2:])<0 or max(values[2:])>255: return
        return values
    except ValueError: return

outcomes=('无有效字段','仅百分比','仅公里','两项齐全','超时','回包超出蓝牙 MTU','其他失败','跳过','中断')
def energy86(line):
    body,_,crc=line.rstrip().rpartition(b',')
    try:
        if len(crc)!=8 or roadlog67.fnv(body)!=int(crc,16): return
        if not body.startswith(b'L86,E,'): return
        v=tuple(map(int,body.split(b',')[2:]))
        if len(v)!=21 or not 0<=v[0]<=0xffffffff or min(v[1:])<0 or max(v[1:])>65535: return
        last=v[-2]
        if last==0:
            if any(v[1:]): return
        elif not v[0] or last>18 or not v[last]: return
        return v
    except ValueError: return

def describe86(dest,report,v):
    boot,*counters,last,ms=v
    if not boot:
        return ['没有已保存的电量记录。']
    captured=next((row[1] for row in report[4][1] if row[2]==boot),None)
    when='本次开机' if boot==report[4][0][0] else f'供电记录第 {captured} 次' if captured else f'历史开机标记 {boot}'
    info=[f'最近一份电量记录来自{when}，统计可能截止于断电前的保存点。']
    if not last:
        return info+['当时已经进入车辆表盘，前 5 秒内没有启动独立电量查询。']
    with (dest/'电量诊断.csv').open('x',encoding='utf-8-sig',newline='') as f:
        wr=csv.writer(f)
        wr.writerow(['启动标记','挡位','查询次数',*outcomes,'末次结果','末次用时ms'])
        for lane,gear in enumerate('PD'):
            group=counters[lane*9:lane*9+9]
            n=sum(group)
            latest=(last-1)//9==lane
            wr.writerow([boot,gear,n,*group,outcomes[(last-1)%9] if latest else '',ms if latest else ''])
            if n:
                info.append(f'{gear} 挡独立查询 {n} 次，收到百分比 {group[1]+group[3]} 次、公里 {group[2]+group[3]} 次。'+
                            '，'.join(f'{label} {group[i]} 次' for i,label in enumerate(outcomes) if group[i])+'。')
    gear='PD'[(last-1)//9]
    info.append(f'末次为 {gear} 挡，{outcomes[(last-1)%9]}，用时 {ms} 毫秒。')
    return info

class Read:
    def __init__(self):
        self.report=roadlog77.Snapshot()
        self.version=None
        self.pending=self.saved=None
        self.frames=0
    def add(self,line):
        event=collector.parse(line)
        if event and event[0]=='H':
            version=event[6]
            if version not in (84,85,86,87,88,89): raise RuntimeError("只支持 lab8.4 至 lab8.9")
            if self.version and version!=self.version: raise RuntimeError("读出期间固件版本变更")
            self.version=version
        # A read may begin in the middle of an unrelated log line.
        # Wait for a checksummed heartbeat before parsing any report.
        if self.version is None: return
        if self.version>=86 and line.startswith(b'L86,'): self.pending=energy86(line)
        if self.version==85 and line.startswith(b'L85,'): self.pending=energy(line)
        if line.startswith(b'L67,H,'):
            self.saved,self.pending=self.pending,None
        report=self.report.add(line)
        if report and self.version:
            if self.version>=86:
                # Even an empty record has a complete, checksummed marker.
                if self.saved is None: return
                return report,self.saved
            self.frames+=1
            # If attached halfway through the first report, wait for the
            # optional energy record that precedes the next report.
            if self.frames<2 and self.version==85 and self.saved is None: return
            pairs={(r[1],r[2]) for r in report[0][1] if r[3]==2}
            saved=self.saved if self.version==85 and self.saved and self.saved[:2] in pairs else None
            return report,saved

def capture(s,timeout=26):
    reads=Read()
    buf=b''
    end=time.monotonic()+timeout
    while time.monotonic()<end:
        *lines,buf=(buf+s.read(s.in_waiting or 1)).split(b'\n')
        buf=buf[-2048:]
        for line in lines:
            result=reads.add(line)
            if result: return reads.version,*result
    raise RuntimeError("未读到带校验的完整诊断，请检查连接。")

def output(dest,version,report,saved):
    dest.mkdir(exist_ok=False,parents=True)
    with (dest/'读取.log').open('x',encoding='utf-8') as log,contextlib.redirect_stdout(log):
        roadlog77.output(dest/'历史',report)
    rows=report[0][1]
    last=next((r for r in reversed(rows) if r[3]==2),None)
    result=[f'当前固件 lab8.{version%10}，历史中可能含有升级前的记录。']
    if version>=86:
        result.extend(describe86(dest,report,saved))
    if last:
        result.append(f'历史中最近停车汇总为第 {last[2]} 趟，挂 D 后约 {last[5]/60000:.1f} 分钟。中断 {last[6]} 次，恢复 {last[7]} 次，最长车速更新间隔 {last[8]/1000:.2f} 秒。')
    if version==85 and saved:
        seq,trip,n,soc,km,slower=saved
        with (dest/'行车电量统计.csv').open('x',encoding='utf-8-sig',newline='') as f:
            wr=csv.writer(f)
            wr.writerow(['停车汇总号','路测号','D挡合并请求','电量字段次数','续航字段次数','12.5毫秒时速样本'])
            wr.writerow(saved)
        result.append(f'第 {trip} 趟 D 挡合并查询 {n} 次，收到电量字段 {soc} 次、续航字段 {km} 次。实测 12.5 毫秒连接间隔的时速样本有 {slower} 个。各项计数达到 255 后停止累加。')
    elif version==85:
        result.append('尚无可核对的 lab8.5 行车电量汇总。旧记录缺少这一项，不能视为车辆没有返回电量。')
    if report[0][0][3] or report[0][0][4]:
        result.append('有存储错误或记录跳过，历史可能不完整。')
    summary='\n'.join(result)+'\n'
    (dest/'结果.txt').write_text(summary,encoding='utf-8')
    print(summary,dest)

def main():
    print('正在只读核对记录，请保持数据线连接。')
    with collector.serial_open() as port:
        snapshot=capture(port)
    output(Path.cwd()/datetime.now().strftime('路测记录-%Y%m%d-%H%M%S-%f'),*snapshot)

if __name__=='__main__':
    try: main()
    except (OSError,RuntimeError) as exc:raise SystemExit(str(exc))
