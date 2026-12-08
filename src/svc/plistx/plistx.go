// Package plistx 读 Mac 的 XML plist（ioreg -a 的输出、LaunchAgent 的 plist）。只认组网服务用到的几种值，
// 为这点事不引第三方库。
package plistx

import (
	"bytes"
	"encoding/xml"
)

// Decode 解析 XML plist 里用得到的几种值：dict → map[string]any、array → []any、true / false → bool，
// 其余（string、integer、date……）都当字符串。
func Decode(b []byte) (any, error) {
	d := xml.NewDecoder(bytes.NewReader(b))
	var value func(start xml.StartElement) (any, error)
	value = func(start xml.StartElement) (any, error) {
		switch start.Name.Local {
		case "dict":
			m := map[string]any{}
			var key string
			for {
				t, err := d.Token()
				if err != nil {
					return nil, err
				}
				switch e := t.(type) {
				case xml.EndElement:
					return m, nil
				case xml.StartElement:
					if e.Name.Local == "key" {
						var k string
						if err := d.DecodeElement(&k, &e); err != nil {
							return nil, err
						}
						key = k
						continue
					}
					v, err := value(e)
					if err != nil {
						return nil, err
					}
					m[key] = v
				}
			}
		case "array":
			var a []any
			for {
				t, err := d.Token()
				if err != nil {
					return nil, err
				}
				switch e := t.(type) {
				case xml.EndElement:
					return a, nil
				case xml.StartElement:
					v, err := value(e)
					if err != nil {
						return nil, err
					}
					a = append(a, v)
				}
			}
		case "true", "false":
			if err := d.Skip(); err != nil {
				return nil, err
			}
			return start.Name.Local == "true", nil
		default:
			var s string
			if err := d.DecodeElement(&s, &start); err != nil {
				return nil, err
			}
			return s, nil
		}
	}
	for {
		t, err := d.Token()
		if err != nil {
			return nil, err
		}
		if e, ok := t.(xml.StartElement); ok && e.Name.Local != "plist" {
			return value(e)
		}
	}
}
