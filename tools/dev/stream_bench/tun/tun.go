// 台架走真线路时 Mac 那一头：从隧道收到的包按前两字节的端口号交给本机的接收端，接收端发的反过来送回去。
package main

import (
	"net"
	"sync"
	"time"
)

func main() {
	c, err := net.ListenUDP("udp", &net.UDPAddr{Port: 47719})
	if err != nil {
		panic(err)
	}
	_ = c.SetReadBuffer(6 << 20)
	var mu sync.Mutex
	var far *net.UDPAddr
	type side struct {
		l    *net.UDPConn
		near *net.UDPAddr
	}
	sides := map[int]*side{}
	for _, p := range []int{8998, 8999, 9000} {
		l, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: p})
		if err != nil {
			panic(err)
		}
		_ = l.SetWriteBuffer(6 << 20)
		s := &side{l: l}
		sides[p] = s
		go func(p int) {
			b := make([]byte, 65536)
			b[0], b[1] = byte(p>>8), byte(p)
			for {
				n, from, err := l.ReadFromUDP(b[2:])
				if err != nil {
					time.Sleep(time.Millisecond)
					continue
				}
				mu.Lock()
				s.near = from
				to := far
				mu.Unlock()
				if to != nil {
					_, _ = c.WriteToUDP(b[:n+2], to)
				}
			}
		}(p)
	}
	b := make([]byte, 65536)
	for {
		n, from, err := c.ReadFromUDP(b)
		if err != nil || n < 2 {
			continue
		}
		mu.Lock()
		far = from
		var to *net.UDPAddr
		s := sides[int(b[0])<<8|int(b[1])]
		if s != nil {
			to = s.near
		}
		mu.Unlock()
		if to != nil {
			_, _ = s.l.WriteToUDP(b[2:n], to)
		}
	}
}
