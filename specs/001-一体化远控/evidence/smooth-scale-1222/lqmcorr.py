import json,glob,os,time,datetime as D
d=os.path.dirname(os.path.abspath(__file__)); Q=[]
for l in open(d+'/lqm.txt'):
    a=l.split()
    if len(a)>=9: Q.append((D.datetime.fromisoformat('2026-12-22 '+a[0]).timestamp(),[float(x) for x in a[1:]]))
F=[]
for f in ('st20.json','st40.json'):
    R=json.load(open(d+'/'+f)); b=min(r[2]-r[1] for r in R); F+=[(r[3],(r[2]-r[1]-b)*1000,f) for r in R]
for f in glob.glob(d+'/udp_*.json')+glob.glob(d+'/k_*.json'):
    R=json.load(open(f)); b=min(r[5]-r[4] for r in R); F+=[(r[7],(r[6]-r[4]-b)*1000,os.path.basename(f)) for r in R]
print('time      cca% self other interf snr | frames  >17ms  >50ms  max')
rows=[]
for i,(t,q) in enumerate(Q):
    p=Q[i-1][0] if i else t-5
    L=[l for w,l,_ in F if p<w<=t]
    if len(L)<60: continue
    rows.append((q[2],q[4],q[5],100*sum(x>17 for x in L)/len(L),100*sum(x>50 for x in L)/len(L),max(L)))
    print(time.strftime('%H:%M:%S',time.localtime(t)),' %5.1f %4d %5d %6d %4d | %5d %6.1f %6.1f %6.0f'%(q[2],q[3],q[4],q[5],q[1],len(L),rows[-1][3],rows[-1][4],rows[-1][5]))
def corr(a,b):
    n=len(a); ma,mb=sum(a)/n,sum(b)/n; va=sum((x-ma)**2 for x in a)**.5; vb=sum((x-mb)**2 for x in b)**.5
    return sum((x-ma)*(y-mb) for x,y in zip(a,b))/(va*vb) if va*vb else 0
if len(rows)>3:
    for n,k in (('cca',0),('other',1),('interference',2)): print('correlation',n,'vs late frames: %.2f'%corr([r[k] for r in rows],[r[3] for r in rows]),' vs >50ms: %.2f'%corr([r[k] for r in rows],[r[4] for r in rows]))
