# 用实测的到达时刻（PC 每秒 60 帧发到用户 Mac，走隧道和 Wi-Fi）回放几种显示节奏，比较重复帧、顿挫和多出来的延迟
import json,os,sys,math,random
from collections import deque
P=os.path.join(os.path.dirname(os.path.abspath(__file__)),'traces'); T=1000/60
def traces():
    out={}
    for f in ('st20.json','st40.json'):
        R=sorted(json.load(open(os.path.join(P,f))),key=lambda r:r[1]); b=min(r[2]-r[1] for r in R)
        out['TCP '+f[2:4]+'M']=[((r[1]-R[0][1])*1000,(r[2]-r[1]-b)*1000) for r in R]
    for f in sorted(os.listdir(P)):
        if f.startswith(('udp_','k_')) and f.endswith('.json'):
            R=sorted(json.load(open(os.path.join(P,f))),key=lambda r:r[4]); b=min(r[6]-r[4] for r in R)
            out[f[:-5]]=[((r[4]-R[0][4])*1000,(r[6]-r[4]-b)*1000) for r in R]
    return out
def decode(tr,d):
    o=[];p=-1e9
    for s,l in tr:
        p=max(s+l,p)+d; o.append((p,s))
    return o                                   # (解码完成时刻, 发送时刻)
def vs(hz,phase,end):
    t=1000/hz*1.0005; return [phase+i*t for i in range(int(end/t)+4)]
R=1.0; L=1.0
def today(D,V,hz):                             # 到一帧画一帧，合成器取最新的
    sh=[];n=-1
    for v in V:
        while n+1<len(D) and D[n+1][0]+R<=v-L: n+=1
        sh.append(n)
    return sh
def pacer(D,V,hz,trim=0,wait=None,cap=3,ratio=1,late_drop=False):
    # 队列式：每次刷新取最旧的一帧。trim=队列连续多少秒没空过就丢一帧收延迟；wait=队列空时最多等几毫秒；ratio=一帧占几次刷新
    sh=[];q=deque();h=deque();i=0;last=-1;ne=0;since=99;N=len(D); per=1000/hz
    w=(max(int(1000//hz),3)-3) if wait is None else wait
    for v in V:
        while i<N and D[i][0]<=v:
            if len(q)==cap: q.popleft()
            q.append(i); i+=1
        since+=1
        if trim:
            ne=ne+1 if len(q)>1 or (q and since<ratio) else 0
            if ne>=trim*hz: q.popleft(); ne=0
        else:
            tg=3 if any(x<=1 for x in h) else 1
            if len(h)==hz//2: h.popleft()
            h.append(len(q))
            while len(q)>tg: q.popleft()
        if since>=ratio or len(q)>1:
            if q: last=q.popleft(); since=0
            elif i<N and D[i][0]<=v+w: last=i; i+=1; since=0
        sh.append(last)
    # 取出后立刻画，下一次刷新才上屏
    return [-1]+sh[:-1]
def stamp(D,V,hz,pct,cap,win=300,floor=1.5):
    # 时间戳式：显示“发送时刻+最小延迟+缓冲”已到的最新一帧；缓冲=最近晚到量的分位数，立刻加大、慢慢缩小
    sh=[];late=deque(maxlen=win);buf=floor;i=0;last=-1;N=len(D);per=1000/hz
    for v in V:
        t=v-L-R
        while i<N and D[i][0]<=t:
            late.append(D[i][0]-D[i][1]); i+=1
        if late:
            s=sorted(late); mn=s[0]; want=min(max(s[min(len(s)-1,int(pct*len(s)))]-mn,floor),cap)
            buf=want if want>buf else max(want,buf-0.02*per)
            n=last
            while n+1<i and D[n+1][1]+mn+buf<=v+per/2-L-R+per/2: n+=1
            last=n
        sh.append(last)
    return sh
def score(sh,V,D,hz,warm=1500,expect=1):
    rep=skip=hit=0; dl=[]; run=0; prev=None; n0=None
    for k,v in enumerate(V):
        if v<warm or sh[k]<0: prev=sh[k]; continue
        if v>D[-1][0]-200: break
        n0=v if n0 is None else n0; end=v
        if sh[k]==prev:
            run+=1
            if run>=expect: rep+=1
            if run==3*expect: hit+=1
        else:
            if prev is not None and prev>=0: skip+=max(0,sh[k]-prev-1)
            run=0; dl.append(v-D[sh[k]][1])
        prev=sh[k]
    s=(end-n0)/1000; dl.sort()
    return rep/s,skip/s,hit/s,sum(dl)/len(dl),dl[int(.95*len(dl))]
if __name__=='__main__':
    TR=traces()
    for dec,label in ((8.4,'Mac 4K, decode 8.4 ms'),(3.8,'Mac 2560x1440, decode 3.8 ms')):
        print('=====',label,' columns: repeats/s  skips/s  freezes>=50ms/s  mean delay  p95 delay')
        for name,tr in TR.items():
            D=decode(tr,dec); hz=60; print(name,'frames',len(D))
            for pn,fn in (('today',lambda D,V:today(D,V,hz)),('stock pacer',lambda D,V:pacer(D,V,hz)),
                          ('trim 2s',lambda D,V:pacer(D,V,hz,trim=2)),('trim 1s',lambda D,V:pacer(D,V,hz,trim=1)),('trim 0.5s',lambda D,V:pacer(D,V,hz,trim=.5)),
                          ('stamp p90 cap33',lambda D,V:stamp(D,V,hz,.90,33)),('stamp p95 cap33',lambda D,V:stamp(D,V,hz,.95,33)),('stamp p97 cap50',lambda D,V:stamp(D,V,hz,.97,50))):
                a=[]
                for ph in range(0,16,2):
                    V=vs(hz,ph,D[-1][0]); a.append(score(fn(D,V),V,D,hz))
                print('   %-16s %5.1f %5.1f %5.2f %6.1f %6.1f'%((pn,)+tuple(sum(x[j] for x in a)/len(a) for j in range(5))))
