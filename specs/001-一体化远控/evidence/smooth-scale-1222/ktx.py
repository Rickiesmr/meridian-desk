# 在本机跑：交替比较 Mac 回发小包的几种间隔。用法 ktx.py 码率 轮数 每段秒数 间隔1,间隔2,...
import subprocess,struct,time,sys,json,os,base64,socket
S=os.path.dirname(os.path.abspath(__file__)); mbps=float(sys.argv[1]); rounds=int(sys.argv[2]); seg=int(sys.argv[3]); ivs=sys.argv[4]; K=len(ivs.split(','))
addr=open(os.path.join(S,'..','mac_addr')).read().strip(); ssh=['ssh','-o','BatchMode=yes','rickie@'+addr]
u=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); u.setsockopt(socket.SOL_SOCKET,socket.SO_SNDBUF,4<<20); u.connect((addr,47999)); me=u.getsockname()[0]
code=open(os.path.join(S,'krx.py'),encoding='utf-8').read()
cmd="python3 -c \"import base64;exec(base64.b64decode('%s'))\" 47999 %d %s %s"%(base64.b64encode(code.encode()).decode(),rounds*seg*K+4,ivs,me)
p=subprocess.Popen(ssh+[cmd],stdout=subprocess.PIPE,text=True); assert p.stdout.readline().strip()=='READY'
def wait(t):
    while True:
        d=t-time.perf_counter()
        if d<=0: return
        if d>0.002: time.sleep(d-0.001)
P=1040; n=max(1,round(mbps*1e6/8/60/P)); t0=time.perf_counter()+0.3; f=0; pad=b'x'*(P-20)
for r in range(rounds):
    for k in range(K):
        for i in range(seg*60):
            wait(t0+f/60); ts=time.perf_counter()
            for q in range(n): u.send(struct.pack('<IIHHd',k,r*seg*60+i,q,n,ts)+pad)
            f+=1
for _ in range(5): u.send(struct.pack('<IIHHd',0,0xffffffff,0,0,0.0)); time.sleep(.05)
sent,rows=json.loads(p.stdout.read()); json.dump(rows,open(os.path.join(S,'k_%d.json'%int(time.time())),'w'))
base=min(x[5]-x[4] for x in rows); tot=rounds*seg*60
for k,iv in enumerate(ivs.split(',')):
    R=[x for x in rows if x[0]==k and x[1]%(seg*60)>=15]      # 每段开头 0.25 秒是切换期，不算
    late=sorted((x[6]-x[4]-base)*1000 for x in R); N=len(late); got=sum(x[3] for x in rows if x[0]==k)
    print(f'keepalive {iv:>4} ms (sent {sent[k]:5d}): frames {N} lost pkts {100*(1-got/(tot*n)):.2f}%  late median {late[N//2]:5.1f} p90 {late[int(N*.9)]:5.1f} p99 {late[int(N*.99)]:6.1f} max {late[-1]:6.1f} | >17ms {100*sum(x>17 for x in late)/N:5.2f}% >33ms {100*sum(x>33 for x in late)/N:5.2f}% >50ms {100*sum(x>50 for x in late)/N:5.2f}% >100ms {100*sum(x>100 for x in late)/N:5.2f}%')
