// 单机真推流台架（R-045）：假的组网服务（只答 hostctl）+ 真的推流进程 + 限速的转发器 + 无界面接收端。由 run.py 编译运行。
//
// 为什么要它：自动码率要“控制端判断 → 控制消息 → 编码器真的变小 → 线路不再丢”整条都通才算数，单元测试各测一段；
// 真线路上两台电脑都在用户手里，不能随便开流。这里除了线路是模拟的，其余都是真程序；加 -real 时线路也是真的。
// 不截屏：推流进程是 make_host.py 编的台架版，画面是合成的。
package main

import (
	"bytes"
	"context"
	"crypto/rand"
	"crypto/rsa"
	"crypto/tls"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/hex"
	"encoding/pem"
	"flag"
	"fmt"
	"io"
	"log"
	"math/big"
	"net"
	"net/http"
	"net/url"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	"google.golang.org/grpc"

	pb "meridiandesk/svc/protocol/hostctlpb"
)

const (
	port   = 8989 // 推流进程的 HTTP 端口：避开已装的那套（47989）和系统随机分配的端口段
	hostIP = "127.0.0.1"
	lineIP = "127.0.0.2" // 接收端连这个地址，经过限速器
	// 一个包在真线路上还要背：里层 IPv4+UDP 28、WireGuard 32、外层 IPv6+UDP 48
	overhead = 108
)

type stub struct {
	pb.UnimplementedHostCtlServer
	id         *pb.ServerIdentity
	subscribed chan struct{}
	once       sync.Once
}

func (s *stub) AuthorizeStream(context.Context, *pb.AuthorizeStreamRequest) (*pb.AuthorizeStreamReply, error) {
	return &pb.AuthorizeStreamReply{Allowed: true}, nil
}
func (s *stub) StreamEnded(context.Context, *pb.StreamEndedRequest) (*pb.Empty, error) {
	return &pb.Empty{}, nil
}
func (s *stub) GetServerIdentity(context.Context, *pb.Empty) (*pb.ServerIdentity, error) {
	return s.id, nil
}
func (s *stub) Commands(_ *pb.Empty, st grpc.ServerStreamingServer[pb.HostCommand]) error {
	s.once.Do(func() { close(s.subscribed) })
	<-st.Context().Done()
	return nil
}
func (s *stub) Kicked(context.Context, *pb.KickedRequest) (*pb.Empty, error) { return &pb.Empty{}, nil }
func (s *stub) ReportDisplays(_ context.Context, d *pb.Displays) (*pb.Empty, error) {
	log.Printf("displays: %v", d)
	return &pb.Empty{}, nil
}

func cert(cn string) (certPEM, keyPEM []byte) {
	key, err := rsa.GenerateKey(rand.Reader, 2048)
	must(err)
	tpl := &x509.Certificate{SerialNumber: big.NewInt(time.Now().UnixNano()), Subject: pkix.Name{CommonName: cn},
		NotBefore: time.Now().Add(-time.Hour), NotAfter: time.Now().Add(24 * time.Hour)}
	der, err := x509.CreateCertificate(rand.Reader, tpl, tpl, &key.PublicKey, key)
	must(err)
	k, err := x509.MarshalPKCS8PrivateKey(key)
	must(err)
	return pem.EncodeToMemory(&pem.Block{Type: "CERTIFICATE", Bytes: der}), pem.EncodeToMemory(&pem.Block{Type: "PRIVATE KEY", Bytes: k})
}

func must(err error) {
	if err != nil {
		log.Fatal(err)
	}
}

// policer 令牌桶：桶里没额度就扔。rate 为 0 时不限。
type policer struct {
	mu          sync.Mutex
	rate, burst float64 // 字节每秒、字节
	tokens      float64
	last        time.Time
	pass, drop  atomic.Int64
	passBytes   atomic.Int64
}

func (p *policer) ok(n int) bool {
	n += overhead
	p.mu.Lock()
	defer p.mu.Unlock()
	if p.rate > 0 {
		now := time.Now()
		p.tokens = min(p.burst, p.tokens+now.Sub(p.last).Seconds()*p.rate)
		p.last = now
		if p.tokens < float64(n) {
			p.drop.Add(1)
			return false
		}
		p.tokens -= float64(n)
	}
	p.pass.Add(1)
	p.passBytes.Add(int64(n))
	return true
}

func (p *policer) set(mbps, burstKB float64) {
	p.mu.Lock()
	p.rate, p.burst, p.tokens, p.last = mbps*1e6/8, burstKB*1000, burstKB*1000, time.Now()
	p.mu.Unlock()
}

func relayUDP(prt int, down *policer) {
	l, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.ParseIP(lineIP), Port: prt})
	must(err)
	_ = l.SetReadBuffer(8 << 20)
	_ = l.SetWriteBuffer(8 << 20)
	var mu sync.Mutex
	peers := map[string]*net.UDPConn{}
	go func() {
		buf := make([]byte, 65536)
		for {
			n, from, err := l.ReadFromUDP(buf)
			if err != nil {
				continue // Windows 上对端端口关了会报错，下一个包照收
			}
			mu.Lock()
			c := peers[from.String()]
			if c == nil {
				c, err = net.DialUDP("udp4", nil, &net.UDPAddr{IP: net.ParseIP(hostIP), Port: prt})
				must(err)
				_ = c.SetReadBuffer(8 << 20)
				peers[from.String()] = c
				go func(c *net.UDPConn, to *net.UDPAddr) {
					b := make([]byte, 65536)
					for {
						n, err := c.Read(b)
						if err != nil {
							time.Sleep(time.Millisecond)
							continue
						}
						if down.ok(n) {
							_, _ = l.WriteToUDP(b[:n], to)
						}
					}
				}(c, from)
			}
			mu.Unlock()
			_, _ = c.Write(buf[:n])
		}
	}()
}

// tunnelUDP 真线路：推流进程发出来的包加两字节端口号，原样发给那台电脑上的 tun（mac 端），反方向同理。不限速，线路就是真的。
// 由这边先发，不用在这台电脑上开防火墙。
func tunnelUDP(ports []int, remote string, down *policer) {
	c, err := net.Dial("udp", remote)
	must(err)
	_ = c.(*net.UDPConn).SetReadBuffer(8 << 20)
	_ = c.(*net.UDPConn).SetWriteBuffer(8 << 20)
	var mu sync.Mutex
	local := map[int]*net.UDPConn{}
	for _, p := range ports {
		l, err := net.DialUDP("udp4", nil, &net.UDPAddr{IP: net.ParseIP(hostIP), Port: p})
		must(err)
		_ = l.SetReadBuffer(8 << 20)
		local[p] = l
		go func(p int, l *net.UDPConn) {
			b := make([]byte, 65536)
			b[0], b[1] = byte(p>>8), byte(p)
			for {
				n, err := l.Read(b[2:])
				if err != nil {
					time.Sleep(time.Millisecond)
					continue
				}
				down.ok(n)
				_, _ = c.Write(b[:n+2])
			}
		}(p, l)
	}
	go func() { // 让对面先知道往哪回，也让 NAT 开着
		for {
			_, _ = c.Write([]byte{0, 0})
			time.Sleep(500 * time.Millisecond)
		}
	}()
	go func() {
		b := make([]byte, 65536)
		for {
			n, err := c.Read(b)
			if err != nil {
				time.Sleep(time.Millisecond)
				continue
			}
			if n < 2 {
				continue
			}
			mu.Lock()
			l := local[int(b[0])<<8|int(b[1])]
			mu.Unlock()
			if l != nil {
				_, _ = l.Write(b[2:n])
			}
		}
	}()
}

func relayTCP(prt int) {
	l, err := net.Listen("tcp4", fmt.Sprintf("%s:%d", lineIP, prt))
	must(err)
	go func() {
		for {
			a, err := l.Accept()
			if err != nil {
				return
			}
			go func() {
				b, err := net.Dial("tcp4", net.JoinHostPort(hostIP, fmt.Sprint(prt)))
				if err != nil {
					a.Close()
					return
				}
				go func() { _, _ = io.Copy(b, a); _ = b.(*net.TCPConn).CloseWrite() }()
				_, _ = io.Copy(a, b)
				a.Close()
				b.Close()
			}()
		}
	}()
}

func tag(body, name string) string {
	m := regexp.MustCompile("<" + name + ">([^<]*)</" + name + ">").FindStringSubmatch(body)
	if m == nil {
		return ""
	}
	return m[1]
}

func main() {
	sun := flag.String("sunshine", "", "推流进程")
	client := flag.String("client", "", "接收端")
	shaders := flag.String("dir", "", "推流进程的构建目录（build/sunshine）")
	work := flag.String("work", "", "这一轮的结果目录")
	mbps := flag.Float64("mbps", 54.4, "线路上限（线上，含各层包头），0 = 不限；默认是 2026-12-22 量到的")
	burst := flag.Float64("burst", 9000, "突发额度 KB")
	plan := flag.String("line", "", "线路随时间变：秒:Mbps,秒:Mbps（从接收端启动算）")
	w, h, fps := flag.Int("w", 3840, ""), flag.Int("h", 2160, ""), flag.Int("fps", 60, "")
	rate := flag.Int("kbps", 80000, "画质里选的码率（上限）")
	mode := flag.String("mode", "fixed", "fixed 一直用上限；auto 自动码率")
	start := flag.Int("start", 0, "auto 时的起始码率，0 = 按规则")
	secs := flag.Int("secs", 40, "跑多久")
	codec := flag.String("codec", "hevc", "")
	dump := flag.String("dump", "", "把收到的码流存成文件")
	real := flag.String("real", "", "走真线路：对面 Mac 的 ssh 目标（用户@地址），接收端已经由 run.py 编在它的 ~/stream_bench 里")
	flag.Parse()

	must(os.MkdirAll(*work, 0o755))
	hostCert, hostKey := cert("Sunshine Gamestream Host")
	s := &stub{id: &pb.ServerIdentity{CertPem: string(hostCert), KeyPem: string(hostKey), UniqueId: "BENCH00000000001"}, subscribed: make(chan struct{})}
	gl, err := net.Listen("tcp4", "127.0.0.1:0")
	must(err)
	gs := grpc.NewServer()
	pb.RegisterHostCtlServer(gs, s)
	go func() { must(gs.Serve(gl)) }()

	conf := filepath.Join(*work, "sunshine.conf")
	slash := func(n string) string { return filepath.ToSlash(filepath.Join(*work, n)) }
	must(os.WriteFile(filepath.Join(*work, "apps.json"), []byte(`{"env":{},"apps":[{"name":"Desktop","image-path":"desktop.png"}]}`), 0o644))
	_ = os.Remove(filepath.Join(*work, "sunshine.log"))
	must(os.WriteFile(conf, []byte(strings.Join([]string{
		fmt.Sprintf("port = %d", port), "sunshine_name = bench", "bind_address = " + hostIP,
		"file_state = " + slash("state.json"), "credentials_file = " + slash("credentials.json"),
		"pkey = " + slash("key.pem"), "cert = " + slash("cert.pem"), "file_apps = " + slash("apps.json"),
		"log_path = " + slash("sunshine.log"), "min_log_level = info", "origin_web_ui_allowed = pc",
		"stream_audio = disabled", // 不碰这台电脑的声音
		"capture = wgc",           // 台架版把这条路换成合成画面
		"encoder = nvenc", "keyboard = disabled", "mouse = disabled", "controller = disabled", ""}, "\n")), 0o644))

	sunCmd := exec.Command(*sun, conf)
	sunCmd.Dir = *shaders // 着色器按工作目录找
	sunCmd.Env = append(os.Environ(), "MERIDIANDESK_HOSTCTL=http://"+gl.Addr().String(),
		"PATH="+`C:\msys64\ucrt64\bin;`+os.Getenv("PATH"))
	so, err := os.Create(filepath.Join(*work, "sun-stdout.txt"))
	must(err)
	sunCmd.Stdout, sunCmd.Stderr = so, so
	must(sunCmd.Start())
	defer func() { _ = sunCmd.Process.Kill(); _, _ = sunCmd.Process.Wait() }()
	fail := func(f string, a ...any) {
		_ = sunCmd.Process.Kill()
		log.Fatalf(f, a...)
	}
	select {
	case <-s.subscribed:
	case <-time.After(90 * time.Second):
		fail("推流进程 90 秒没订阅上")
	}

	cc, ck := cert("NVIDIA GameStream Client")
	pair, err := tls.X509KeyPair(cc, ck)
	must(err)
	hc := &http.Client{Timeout: 30 * time.Second, Transport: &http.Transport{TLSClientConfig: &tls.Config{InsecureSkipVerify: true, Certificates: []tls.Certificate{pair}}}}
	get := func(path string, q url.Values) string {
		r, err := hc.Get(fmt.Sprintf("https://%s:%d/%s?%s", hostIP, port-5, path, q.Encode()))
		if err != nil {
			return "ERR " + err.Error()
		}
		defer r.Body.Close()
		b, _ := io.ReadAll(r.Body)
		return string(b)
	}
	base := url.Values{"uniqueid": {"0123456789ABCDEF"}, "uuid": {"bench"}}
	info := ""
	for i := 0; i < 60; i++ {
		if info = get("serverinfo", base); strings.Contains(info, `status_code="200"`) {
			break
		}
		time.Sleep(500 * time.Millisecond)
	}
	if !strings.Contains(info, `status_code="200"`) {
		fail("serverinfo: %.300s", info)
	}
	app := tag(get("applist", base), "ID")

	var key [16]byte
	_, _ = rand.Read(key[:])
	riID := 1234567
	q := url.Values{"uniqueid": {"0123456789ABCDEF"}, "uuid": {"bench"}, "appid": {app},
		"mode": {fmt.Sprintf("%dx%dx%d", *w, *h, *fps)}, "additionalStates": {"1"}, "sops": {"0"},
		"rikey": {hex.EncodeToString(key[:])}, "rikeyid": {fmt.Sprint(riID)}, "localAudioPlayMode": {"1"},
		"surroundAudioInfo": {"196610"}, "remoteControllersBitmap": {"0"}, "gcmap": {"0"}, "gcpersist": {"0"},
		"corever": {"1"}, "meridiandesk_grant": {"bench"}, "meridiandesk_cursor": {"local"}}
	t0 := time.Now()
	res := get("launch", q)
	sess := tag(res, "sessionUrl0")
	if sess == "" {
		fail("launch: %.400s", res)
	}
	log.Printf("launch %.2f s, %s", time.Since(t0).Seconds(), sess)
	down := &policer{}
	seenIP, remote := lineIP, ""
	if *real != "" {
		remote = (*real)[strings.Index(*real, "@")+1:]
		seenIP = hostIP // 接收端在 Mac 上连它自己的 127.0.0.1，tun 和 ssh -R 送过来
		tunnelUDP([]int{port + 9, port + 10, port + 11}, net.JoinHostPort(remote, "47719"), down)
	} else {
		sess = strings.Replace(sess, hostIP, lineIP, 1)
		down.set(*mbps, *burst)
		relayTCP(port + 21)
		for _, p := range []int{9, 10, 11} {
			relayUDP(port+p, down)
		}
	}

	out, err := os.Create(filepath.Join(*work, "client.txt"))
	must(err)
	args := []string{seenIP, sess, tag(info, "appversion"), tag(info, "GfeVersion"), tag(info, "ServerCodecModeSupport"),
		fmt.Sprint(*w), fmt.Sprint(*h), fmt.Sprint(*fps), fmt.Sprint(*rate), hex.EncodeToString(key[:]), fmt.Sprint(riID),
		fmt.Sprint(*secs), *mode, fmt.Sprint(*start), *codec, *dump}
	cl := exec.Command(*client, args...)
	if remote != "" {
		for i, a := range args {
			args[i] = "'" + a + "'"
		}
		rt := fmt.Sprintf("127.0.0.1:%d:127.0.0.1:%d", port+21, port+21)
		sh := fmt.Sprintf("cd ~/stream_bench && { ./tun & T=$!; sleep 1; ./client %s; kill $T; }", strings.Join(args, " "))
		cl = exec.Command("ssh", "-o", "BatchMode=yes", "-o", "ExitOnForwardFailure=yes", "-R", rt, *real, sh)
	}
	cl.Stdout = out
	var cerr bytes.Buffer
	cl.Stderr = &cerr
	must(cl.Start())
	began := time.Now()
	line, err := os.Create(filepath.Join(*work, "line.csv"))
	must(err)
	stop := make(chan struct{})
	go func() {
		type step struct {
			at   float64
			mbps float64
		}
		var steps []step
		for _, f := range strings.Split(*plan, ",") {
			var st step
			if _, err := fmt.Sscanf(f, "%f:%f", &st.at, &st.mbps); err == nil {
				steps = append(steps, st)
			}
		}
		cur := *mbps
		tk := time.NewTicker(100 * time.Millisecond)
		for {
			select {
			case <-stop:
				return
			case <-tk.C:
			}
			el := time.Since(began).Seconds()
			for len(steps) > 0 && el >= steps[0].at {
				cur = steps[0].mbps
				down.set(cur, *burst)
				steps = steps[1:]
			}
			fmt.Fprintf(line, "%.2f,%.1f,%d,%d,%d\n", el, cur, down.pass.Load(), down.drop.Load(), down.passBytes.Load())
		}
	}()
	done := make(chan error, 1)
	go func() { done <- cl.Wait() }()
	select {
	case err = <-done:
	case <-time.After(time.Duration(*secs+40) * time.Second):
		_ = cl.Process.Kill()
		err = <-done
	}
	close(stop)
	log.Printf("client: %v %s", err, strings.TrimSpace(cerr.String()))
	log.Printf("line: pass %d drop %d", down.pass.Load(), down.drop.Load())
}
