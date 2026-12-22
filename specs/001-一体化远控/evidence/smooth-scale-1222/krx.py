# 在 Mac 上跑：收画面一样的 UDP 包，同时按当前这一段的要求隔几毫秒往回发一个小包（让无线网卡别打瞌睡）
import socket,struct,time,json,sys,threading
port,secs,ivs,back=int(sys.argv[1]),float(sys.argv[2]),[float(x) for x in sys.argv[3].split(',')],sys.argv[4]
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.setsockopt(socket.SOL_SOCKET,socket.SO_RCVBUF,4<<20); s.bind(('0.0.0.0',port)); s.settimeout(3)
k=[0]; run=[True]; sent=[0]*len(ivs)
def keep():
    u=socket.socket(socket.AF_INET,socket.SOCK_DGRAM)
    while run[0]:
        iv=ivs[k[0]]
        if iv<=0: time.sleep(.005); continue
        try: u.sendto(b'k'*24,(back,9)); sent[k[0]]+=1
        except OSError: pass
        time.sleep(iv/1000)
threading.Thread(target=keep,daemon=True).start()
print('READY',flush=True); fr={}; end=time.monotonic()+secs+6
while time.monotonic()<end:
    try: b=s.recv(2048)
    except socket.timeout: break
    t=time.monotonic(); r,seq,idx,n,ts=struct.unpack_from('<IIHHd',b)
    if seq==0xffffffff: break
    k[0]=r; key=(r,seq); q=fr.get(key)
    if q is None: fr[key]=[n,1,ts,t,t]
    else: q[1]+=1; q[4]=t
run[0]=False; off=time.time()-time.monotonic()
print(json.dumps([sent,[[a[0],a[1]]+v+[round(v[4]+off,3)] for a,v in fr.items()]]))
