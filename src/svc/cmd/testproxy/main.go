//go:build fakenet

// testproxy 让验收驱动层（Python，tests/acceptance/driver.py）用 JSON 调组网服务的本机接口：驱动层扮演主界面、
// 后台模式和推流进程，调用的是真实的 ipc / hostctl 接口（design.md「验收驱动层架构」）。只在测试构建里编。
//
// 为什么不在 Python 里直接用 gRPC：省掉在测试机上装 grpcio 和生成 Python 代码，契约只生成 Go 一份。
//
// 协议：标准输入每行一个请求，标准输出每行一个结果，都是 JSON。
//
//	请求 {"id":1,"target":"127.0.0.1:5000","method":"/meridiandesk.ipc.v1.MeridianDesk/Login","body":{}}
//	取消 {"id":1,"cancel":true}（结束一条订阅）
//	结果 {"id":1,"msg":{...}}（流式调用每条消息一行），最后 {"id":1,"end":true,"error":"..."}
//
// 消息字段名用 proto 里的写法（snake_case），没填的字段也输出。
package main

import (
	"bufio"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"strings"
	"sync"

	"google.golang.org/grpc"
	"google.golang.org/grpc/credentials/insecure"
	"google.golang.org/protobuf/encoding/protojson"
	"google.golang.org/protobuf/proto"
	"google.golang.org/protobuf/reflect/protoreflect"
	"google.golang.org/protobuf/reflect/protoregistry"

	_ "meridiandesk/svc/protocol/hostctlpb"
	_ "meridiandesk/svc/protocol/ipcpb"
)

type request struct {
	ID     int64           `json:"id"`
	Target string          `json:"target"`
	Method string          `json:"method"`
	Body   json.RawMessage `json:"body"`
	Cancel bool            `json:"cancel"`
}

type proxy struct {
	outMu   sync.Mutex
	out     *bufio.Writer
	mu      sync.Mutex
	conns   map[string]*grpc.ClientConn
	cancels map[int64]context.CancelFunc
}

func main() {
	p := &proxy{out: bufio.NewWriter(os.Stdout), conns: map[string]*grpc.ClientConn{}, cancels: map[int64]context.CancelFunc{}}
	in := bufio.NewScanner(os.Stdin)
	in.Buffer(make([]byte, 4<<20), 4<<20)
	for in.Scan() {
		var r request
		if err := json.Unmarshal(in.Bytes(), &r); err != nil {
			p.emit(map[string]any{"id": 0, "end": true, "error": "请求不是 JSON：" + err.Error()})
			continue
		}
		if r.Cancel {
			p.mu.Lock()
			if c, ok := p.cancels[r.ID]; ok {
				c()
			}
			p.mu.Unlock()
			continue
		}
		go p.call(r)
	}
}

func (p *proxy) emit(v any) {
	b, _ := json.Marshal(v)
	p.outMu.Lock()
	defer p.outMu.Unlock()
	p.out.Write(b)
	p.out.WriteByte('\n')
	p.out.Flush()
}

func (p *proxy) end(id int64, err error) {
	m := map[string]any{"id": id, "end": true}
	if err != nil {
		m["error"] = err.Error()
	}
	p.emit(m)
}

func (p *proxy) conn(target string) (*grpc.ClientConn, error) {
	p.mu.Lock()
	defer p.mu.Unlock()
	if c, ok := p.conns[target]; ok {
		return c, nil
	}
	c, err := grpc.NewClient("passthrough:///"+target, grpc.WithTransportCredentials(insecure.NewCredentials()))
	if err == nil {
		p.conns[target] = c
	}
	return c, err
}

func (p *proxy) call(r request) {
	md, err := method(r.Method)
	if err != nil {
		p.end(r.ID, err)
		return
	}
	in := dynamic(md.Input())
	if len(r.Body) > 0 {
		if err := protojson.Unmarshal(r.Body, in); err != nil {
			p.end(r.ID, err)
			return
		}
	}
	c, err := p.conn(r.Target)
	if err != nil {
		p.end(r.ID, err)
		return
	}
	ctx, cancel := context.WithCancel(context.Background())
	p.mu.Lock()
	p.cancels[r.ID] = cancel
	p.mu.Unlock()
	defer func() {
		cancel()
		p.mu.Lock()
		delete(p.cancels, r.ID)
		p.mu.Unlock()
	}()
	if !md.IsStreamingServer() {
		out := dynamic(md.Output())
		if err := c.Invoke(ctx, r.Method, in, out); err != nil {
			p.end(r.ID, err)
			return
		}
		p.msg(r.ID, out)
		p.end(r.ID, nil)
		return
	}
	s, err := c.NewStream(ctx, &grpc.StreamDesc{ServerStreams: true}, r.Method)
	if err == nil {
		err = s.SendMsg(in)
	}
	if err == nil {
		err = s.CloseSend()
	}
	for err == nil {
		out := dynamic(md.Output())
		if err = s.RecvMsg(out); err == nil {
			p.msg(r.ID, out)
		}
	}
	if ctx.Err() != nil || err == io.EOF {
		err = nil
	}
	p.end(r.ID, err)
}

func (p *proxy) msg(id int64, m proto.Message) {
	b, _ := protojson.MarshalOptions{UseProtoNames: true, EmitUnpopulated: true}.Marshal(m)
	p.emit(map[string]any{"id": id, "msg": json.RawMessage(b)})
}

// method 从 "/包.服务/方法" 找到方法的描述。
func method(full string) (protoreflect.MethodDescriptor, error) {
	parts := strings.Split(strings.TrimPrefix(full, "/"), "/")
	if len(parts) != 2 {
		return nil, fmt.Errorf("方法名不对：%s", full)
	}
	d, err := protoregistry.GlobalFiles.FindDescriptorByName(protoreflect.FullName(parts[0]))
	if err != nil {
		return nil, err
	}
	sd, ok := d.(protoreflect.ServiceDescriptor)
	if !ok {
		return nil, fmt.Errorf("%s 不是服务", parts[0])
	}
	md := sd.Methods().ByName(protoreflect.Name(parts[1]))
	if md == nil {
		return nil, fmt.Errorf("%s 没有方法 %s", parts[0], parts[1])
	}
	return md, nil
}

func dynamic(d protoreflect.MessageDescriptor) proto.Message {
	mt, err := protoregistry.GlobalTypes.FindMessageByName(d.FullName())
	if err != nil {
		panic(err) // 生成代码都已导入，找不到是构建问题
	}
	return mt.New().Interface()
}
