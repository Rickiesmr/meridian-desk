# 看停顿的形状：每次停顿从哪一刻开始、多长、停顿后是不是一下子全到（=网卡不在或路由器压着），间隔有没有规律
import json,sys,glob,time,os
f=sorted(glob.glob(os.path.dirname(os.path.abspath(__file__))+'/udp_*.json'))[int(sys.argv[1]) if len(sys.argv)>1 else -1]
R=json.load(open(f)); base=min(r[5]-r[4] for r in R); R.sort(key=lambda r:r[4])
st=[]; cur=None
for r in R:
    late=(r[6]-r[4]-base)*1000
    if late>25:
        if cur and r[4]-cur['last']<0.06: cur['n']+=1; cur['peak']=max(cur['peak'],late); cur['last']=r[4]; cur['end']=r[6]
        else: cur={'t':r[4],'wall':r[7]-late/1000,'peak':late,'n':1,'last':r[4],'end':r[6]}; st.append(cur)
print(os.path.basename(f),'frames',len(R),'stalls',len(st),'total span %.0f s'%(R[-1][4]-R[0][4]))
prev=None
for s in st:
    w=time.strftime('%H:%M:%S',time.localtime(s['wall']))+'.%03d'%int(s['wall']%1*1000)
    print(w,'peak %5.0f ms'%s['peak'],'frames held %2d'%s['n'],'' if prev is None else 'since prev %5.2f s'%(s['wall']-prev)); prev=s['wall']
