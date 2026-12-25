"""Read a complete lab6.7 through lab7.9 history snapshot from the selected USB device, without reset."""
import csv,struct,time,sys
from datetime import datetime
from pathlib import Path

STEPS=('无','名称','搜索','不可用','连接','服务','特征','描述符','订阅','MTU','链路','写入','会话','队列','主机')
def fnv(raw):
    value=2166136261
    for ch in raw:value=((value^ch)*16777619)&0xffffffff
    return value

def parse(line):
    mark=line.rfind(b'L67,')
    if mark<0:return
    try:
        msg,crc=line[mark:].strip().rsplit(b',',1)
        if len(crc)!=8 or fnv(msg)!=int(crc,16):return
        _,tag,*items=msg.decode('ascii').split(',')
        if tag in ('H','Z') and len(items)==5:
            a=tuple(map(int,items))
            if 0<=a[2]<=32 and min(a)>=0:return tag,a
        if tag=='R' and len(items)==1:
            raw=bytes.fromhex(items[0])
            if len(raw)!=108:return
            values=struct.unpack('<27I',raw)
            schema,n,trip,kind,target=values[:5]
            if (schema==6701 and n>=trip>0 and kind in (1,2) and target in (6,8)
                and fnv(raw[:-4])==values[-1]):return tag,values
    except (ValueError,UnicodeError):return

class Snapshot:
    def __init__(self):
        self.start=None;self.rows={}
    def add(self,line):
        item=parse(line)
        if not item:return
        kind,values=item
        if kind=='H':
            self.start=values;self.rows={}
        elif kind=='R' and self.start:
            if values[1] in self.rows:self.start=None
            else:self.rows[values[1]]=values
        elif kind=='Z':
            match=self.start==values
            self.start=None
            if match and len(self.rows)==values[2] and max(self.rows,default=0)==values[1]:
                return values,[self.rows[i] for i in sorted(self.rows)]

def output(directory,snapshot):
    directory.mkdir(exist_ok=False,parents=True)
    (boot,serial,count,err,missed),rows=snapshot
    def save(name,head,body):
        with (directory/name).open('x',encoding='utf-8-sig',newline='') as f:
            w=csv.writer(f);w.writerow(head.split());w.writerows(body)
    loss=[];summary=[]
    for row in rows:
        schema,idx,trip,kind,target,at,*x,crc=row
        head=[idx,trip,('开机前'if idx<=boot else '本次开机'),target*1.25,at]
        if kind==1:
            reason,step,status,closed,units,*tail=x[:12]
            code,phase,dt,interval,latency,timeout,local,elapsed=x[12:]
            hexval=lambda x:'' if x==0xffffffff else f'0x{x:04X}'
            phase_name={0:'未捕获',1:'故障处理前',2:'故障处理后且本地终止前或未调用',3:'本地终止调用后'}.get(phase,'待查')
            loss.append(head+[{9:'传输异常',12:'无数据'}.get(reason,reason),STEPS[step] if step<len(STEPS) else step,
                         f'0x{status:04X}',closed,units*1.25 if units else '',
                         *('' if i==0xffffffff else i for i in tail),
                         hexval(code),phase_name,'' if dt==0xffffffff else dt,interval*1.25 if interval else '',
                         '' if latency==0xffffffff else latency,timeout*10 if timeout else '',hexval(local),
                         '' if elapsed==0xffffffff else elapsed])
        else:summary.append(head+x)
    base='记录号 路测号 时间范围 目标间隔ms 挂D后ms '
    save('中断明细.csv',base+'触发路径 当时阶段 原始状态码 触发时已取到断开事件 最后测得间隔ms 距上包ms 距查询ms 距首次写入ms 距写入确认ms 距最后分片ms 首次等待ms 查询序号 GAP原码 GAP相对故障时序 GAP与故障相差us GAP间隔ms GAP跳过事件数 监督超时ms 本地终止返回值 等待回调ms',loss)
    save('行程汇总.csv',base+'中断数 恢复数 最长更新间隔ms 最长故障到恢复ms 有效计时 总数 10ms计数 7.5ms计数 申请 回落 最长连续 上次故障到恢复ms 缓变预判 慢包保留 二次重复保留 重复撤回 慢包撤回 部分追上撤回 反向纠正 超时隐藏',summary)
    save('原始数字.csv','版本 记录号 路测号 类别 间隔单位 挂D后ms '+' '.join('值'+str(i) for i in range(1,21))+' 校验值',rows)
    note=f'最近 {count} 条记录，含 {len(summary)} 次停车汇总、{len(loss)} 条中断明细。\n本次开机前最新序号 {boot}，当前最新序号 {serial}。本次启动存取错误 {err}，入队丢失 {missed}。\n'
    if err or missed:note+='记录可能未保存完整。\n'
    note+='每趟最多保留前 16 条中断详情，总数看停车汇总。环形覆盖，缺少历史时不能据此判断未断连。空白为未测得。GAP 在本地终止调用之后到达时，原因码可能只反映清理过程。撤回计数基于算法决策，需与同帧录像核对。\n'
    (directory/'说明.txt').write_text(note,encoding='utf8')
    print(note+str(directory))
