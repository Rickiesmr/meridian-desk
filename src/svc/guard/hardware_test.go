// 电脑形态和 Windows 版本文字的换算表测试（K-13）。
package guard

import "testing"

func TestFormFromModel(t *testing.T) {
	for model, want := range map[string]string{
		"MacBookPro18,3": FormLaptop, "MacBookAir10,1": FormLaptop, "iMac21,1": FormIMac,
		"Macmini9,1": FormMini, "Mac13,1": FormDesktop, "MacPro7,1": FormDesktop, "": FormLaptop,
	} {
		if got := formFromModel(model); got != want {
			t.Errorf("formFromModel(%q) = %q，要 %q", model, got, want)
		}
	}
}

func TestEditionText(t *testing.T) {
	for id, want := range map[string]string{
		"Professional": " 专业版", "Core": " 家庭版", "CoreSingleLanguage": " 家庭版", "Enterprise": " 企业版",
		"Education": " 教育版", "ProfessionalWorkstation": " 专业工作站版", "IoTEnterpriseS": "",
	} {
		if got := editionText(id); got != want {
			t.Errorf("editionText(%q) = %q，要 %q", id, got, want)
		}
	}
}
