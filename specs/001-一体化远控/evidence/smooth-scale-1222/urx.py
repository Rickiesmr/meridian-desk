# 在 Mac 上跑：收 UDP 包，记每包到达时刻；收到结束标记或超时就打印结果（每帧：收到几包、第一包和最后一包晚到多少）
import socket,struct,time,json,sys
port,secs=int(sys.argv[1]),float(sys.argv[2])
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.setsockopt(socket.SOL_SOCKET,socket.SO_RCVBUF,4<<20); s.bind(('0.0.0.0',port)); s.settimeout(3)
print('READY',flush=True); fr={}; end=time.monotonic()+secs+6
while time.monotonic()<end:
    try: b=s.recv(2048)
    except socket.timeout: break
    t=time.monotonic(); run,seq,idx,n,ts=struct.unpack_from('<IIHHd',b)
    if seq==0xffffffff: break
    k=(run,seq); r=fr.get(k)
    if r is None: fr[k]=[n,1,ts,t,t]
    else: r[1]+=1; r[4]=t
off=time.time()-time.monotonic()
print(json.dumps([[k[0],k[1]]+v+[round(v[4]+off,3)] for k,v in fr.items()]))
