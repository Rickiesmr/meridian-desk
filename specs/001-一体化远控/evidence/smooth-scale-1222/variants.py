# 队列式节奏的几种“收延迟”规则，在真实到达时刻和低抖动合成数据上比较
import sys,random,math
from replay import *
def q2(D,V,hz,win=2.0,allow=0,cap=3,ratio=1,burst=None,late=3.0):
    """每次刷新取最旧一帧；空了就等到下次刷新前 late 毫秒。
    收延迟：最近 win 秒里，“少排一帧也赶得上”的刷新没赶上的次数 <= allow，就丢掉一帧（丢帧=跳一次，换 16.7 毫秒延迟）。
    burst：队列长到这个数时立刻丢到 burst（停顿之后快速追上）"""
    sh=[];q=deque();i=0;last=-1;N=len(D);per=1000/hz;w=per-late;since=99
    miss=deque()                          # 最近没有余量的时刻
    n0=V[0]; drop=0
    for v in V:
        while i<N and D[i][0]<=v:
            if len(q)==cap: q.popleft(); drop+=1
            q.append(i); i+=1
        since+=1
        if burst:
            while len(q)>burst: q.popleft(); drop+=1
        # 余量：这次刷新时队列里除了要显示的那帧，还有没有下一帧（或它会在 w 毫秒内到，那么少排一帧也不断）
        nxt = len(q)>=2 or (len(q)==1 and i<N and D[i][0]<=v+w)
        if not nxt: miss.append(v)
        while miss and miss[0]<v-win*1000: miss.popleft()
        if v-n0>win*1000 and len(q)>=1 and nxt and len(miss)<=allow and since>=ratio:
            q.popleft(); drop+=1; n0=v; miss.clear()
        if since>=ratio or len(q)>1:
            if q: last=q.popleft(); since=0
            elif i<N and D[i][0]<=v+w: last=i; i+=1; since=0
        sh.append(last)
    return [-1]+sh[:-1]
def synth(sd,n=3600,seed=1,stall=0):
    rng=random.Random(seed); o=[]
    for k in range(n):
        o.append((k*T,rng.gammavariate(2,sd/math.sqrt(2))+(rng.uniform(20,80) if stall and rng.random()<stall/60 else 0)))
    return o
if __name__=='__main__':
    TR={k:v for k,v in traces().items() if k!='udp_1797929763'}
    for sd in (0.5,1,2,4): TR['synthetic jitter %.1f ms'%sd]=synth(sd)
    TR['synthetic 1 ms + stall every 2 s']=synth(1,stall=.5)
    V_=[('today',lambda D,V,h:today(D,V,h)),('stock pacer',lambda D,V,h:pacer(D,V,h)),
        ('q2 win1',lambda D,V,h:q2(D,V,h,1)),('q2 win2',lambda D,V,h:q2(D,V,h,2)),('q2 win4',lambda D,V,h:q2(D,V,h,4)),
        ('q2 win2 allow1',lambda D,V,h:q2(D,V,h,2,1)),('q2 win4 allow1',lambda D,V,h:q2(D,V,h,4,1)),
        ('q2 win2 burst2',lambda D,V,h:q2(D,V,h,2,0,burst=2)),('q2 win1 burst2',lambda D,V,h:q2(D,V,h,1,0,burst=2)),('q2 win2 cap4',lambda D,V,h:q2(D,V,h,2,0,cap=4))]
    tot={n:[0]*5 for n,_ in V_}
    for name,tr in TR.items():
        D=decode(tr,3.8); print(name,'frames',len(D))
        for pn,fn in V_:
            a=[]
            for ph in range(0,16,2):
                V=vs(60,ph,D[-1][0]); a.append(score(fn(D,V,60),V,D,60))
            m=[sum(x[j] for x in a)/len(a) for j in range(5)]
            print('   %-16s repeats %5.2f skips %5.2f freezes %5.2f  delay %5.1f p95 %5.1f'%((pn,)+tuple(m)))
