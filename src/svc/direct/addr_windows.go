//go:build windows

package direct

import (
	"net/netip"
	"syscall"
	"unsafe"

	"golang.org/x/sys/windows"
)

// ipAdapterAddressDNSEligible 是 IP_ADAPTER_UNICAST_ADDRESS.Flags 的 IP_ADAPTER_ADDRESS_DNS_ELIGIBLE：
// 临时地址（隐私扩展，几小时到一天就换）不登记 DNS、没有这个标志，ipconfig 也是据此写“临时 IPv6 地址”。
// 连接码要用不常换的那个，不然对方刚抄下的码明天就连不上了。
const ipAdapterAddressDNSEligible = 0x01

const dadStatePreferred = 4 // IpDadStatePreferred：地址已确认可用

// PublicIPv6 找本机的公网固定 IPv6 地址：在用的物理网卡上、全球单播、不是临时地址、不是隧道和虚拟网卡的。
// 找不到返回 false（光猫或路由器没开 IPv6、运营商没给、只有临时地址）。
func PublicIPv6() (netip.Addr, bool) {
	size := uint32(15 << 10)
	var buf []byte
	for i := 0; i < 3; i++ {
		buf = make([]byte, size)
		err := windows.GetAdaptersAddresses(windows.AF_INET6,
			windows.GAA_FLAG_SKIP_ANYCAST|windows.GAA_FLAG_SKIP_MULTICAST|windows.GAA_FLAG_SKIP_DNS_SERVER, 0,
			(*windows.IpAdapterAddresses)(unsafe.Pointer(&buf[0])), &size)
		if err == nil {
			break
		}
		if err != windows.ERROR_BUFFER_OVERFLOW {
			return netip.Addr{}, false
		}
		buf = nil
	}
	if buf == nil {
		return netip.Addr{}, false
	}
	for a := (*windows.IpAdapterAddresses)(unsafe.Pointer(&buf[0])); a != nil; a = a.Next {
		if a.OperStatus != windows.IfOperStatusUp || a.IfType == windows.IF_TYPE_SOFTWARE_LOOPBACK || a.IfType == windows.IF_TYPE_TUNNEL {
			continue
		}
		if virtualAdapter(windows.UTF16PtrToString(a.FriendlyName)) || virtualAdapter(windows.UTF16PtrToString(a.Description)) {
			continue
		}
		for u := a.FirstUnicastAddress; u != nil; u = u.Next {
			if u.Flags&ipAdapterAddressDNSEligible == 0 || u.DadState != dadStatePreferred {
				continue
			}
			sa, err := u.Address.Sockaddr.Sockaddr()
			if err != nil {
				continue
			}
			s6, ok := sa.(*syscall.SockaddrInet6)
			if !ok {
				continue
			}
			if ip := netip.AddrFrom16(s6.Addr); Usable(ip) {
				return ip, true
			}
		}
	}
	return netip.Addr{}, false
}
