# 在本机跑：像推流那样每秒 60 帧往 Mac 发 UDP 包，比较不同码率、发法、走隧道还是局域网直发。用法：utx.py 名字:路径:码率:摊开毫秒 ... 秒数
import subprocess,struct,time,sys,json,os,base64,socket
S=os.path.dirname(os.path.abspath(__file__)); secs=float(sys.argv[-1]); plans=[a.split(':') for a in sys.argv[1:-1]]
addr=open(os.path.join(S,'..','mac_addr')).read().strip(); ssh=['ssh','-o','BatchMode=yes','rickie@'+addr]
lan=subprocess.run(ssh+['ipconfig getifaddr en0'],capture_output=True,text=True).stdout.strip()
code=open(os.path.join(S,'urx.py'),encoding='utf-8').read(); port=47999
cmd="python3 -c \"import base64;exec(base64.b64decode('%s'))\" %d %d"%(base64.b64encode(code.encode()).decode(),port,int(secs*len(plans)+4))
p=subprocess.Popen(ssh+[cmd],stdout=subprocess.PIPE,text=True); assert p.stdout.readline().strip()=='READY'
u=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); u.setsockopt(socket.SOL_SOCKET,socket.SO_SNDBUF,4<<20)
def wait(t):
    while True:
        d=t-time.perf_counter()
        if d<=0: return
        if d>0.002: time.sleep(d-0.001)
nf=int(secs*60); start=[time.perf_counter()+0.3+k*(1/60/len(plans)) for k in range(len(plans))]; P=1040
# 几种发法交替进行（每 1 秒换一种），这样同一时刻的 Wi-Fi 好坏对各种发法是公平的
order=[]
for sec in range(int(secs)):
    for k in range(len(plans)): order.append((k,sec))
t0=time.perf_counter()+0.3
for j,(k,sec) in enumerate(order):
    name,path,mbps,spread=plans[k]; dst=(lan if path=='lan' else addr,port); n=max(1,round(float(mbps)*1e6/8/60/P)); sp=float(spread)/1000
    for i in range(60):
        t=t0+j+i/60; wait(t); ts=time.perf_counter(); pad=b'x'*(P-20)
        for q in range(n):
            if sp and q%8==0: wait(t+sp*q/n)
            u.sendto(struct.pack('<IIHHd',k,sec*60+i,q,n,ts)+pad,dst)
for _ in range(5): u.sendto(struct.pack('<IIHHd',0,0xffffffff,0,0,0.0),(addr,port)); time.sleep(.05)
rows=json.loads(p.stdout.read()); json.dump(rows,open(os.path.join(S,'udp_%d.json'%int(time.time())),'w'))
base=min(r[5]-r[4] for r in rows)
for k,(name,path,mbps,spread) in enumerate(plans):
    R=sorted((r for r in rows if r[0]==k),key=lambda r:r[1]); sent=int(secs)*60; n=max(1,round(float(mbps)*1e6/8/60/P))
    late=sorted((r[6]-r[4]-base)*1000 for r in R); N=len(late) or 1; got=sum(r[3] for r in R)
    broken=sent-sum(r[3]==r[2] for r in R); fec=sent-sum(r[3]>=r[2]*0.8 for r in R)
    if not late: print(name,'nothing arrived'); continue
    print(f'{name:14} {path:4} {mbps:>3}M spread {spread:>2}ms: lost {100*(1-got/(sent*n)):5.2f}%  frames short {broken}/{sent} (>20% short {fec})  complete-late median {late[N//2]:5.1f} p90 {late[int(N*.9)]:5.1f} p99 {late[int(N*.99)]:6.1f} max {late[-1]:6.1f} | >17ms {100*sum(x>17 for x in late)/N:4.1f}% >33ms {100*sum(x>33 for x in late)/N:4.1f}% >50ms {100*sum(x>50 for x in late)/N:4.1f}%')
