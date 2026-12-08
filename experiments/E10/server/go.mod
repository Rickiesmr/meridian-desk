module onedesk/e10

go 1.27.4

require (
	github.com/tailscale/go-winio v0.0.0-20231025203758-c4f33415bf55
	google.golang.org/grpc v1.85.0
	onedesk/svc v0.0.0
)

require (
	golang.org/x/net v0.62.0 // indirect
	golang.org/x/sys v0.50.0 // indirect
	golang.org/x/text v0.44.0 // indirect
	google.golang.org/genproto/googleapis/rpc v0.0.0-20260817212433-ac3dfec99bb1 // indirect
	google.golang.org/protobuf v1.36.12 // indirect
)

replace onedesk/svc => ../../../src/svc
