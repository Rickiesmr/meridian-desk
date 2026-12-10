// 私有发布仓库（R-028，2026-12-11 用户定“不要公开给别人，只有软件内关联 GitHub”）：发布仓库是私有的，
// 公开的 releases/latest/download/… 地址对它不可用，改走 GitHub API——先读“最新发布”的文件表，再按文件 API 地址下载，
// 请求都带只读令牌。文件 API 会 302 到存储地址；Go 的 http 客户端跳到别的域名时自己去掉 Authorization，令牌不外传。
package update

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
)

// manifestName 是发布里清单的文件名，签名是它加 .sig。
const manifestName = "update.json"

const (
	acceptRelease = "application/vnd.github+json" // 发布信息（JSON）
	acceptFile    = "application/octet-stream"    // 文件 API 返回文件本身；公开地址不看这个头
)

// request 建 GET 请求；有令牌时带上（只会发往 checkURL 放行的 https 地址，或测试构建的回环地址）。
func (u *Updater) request(ctx context.Context, raw, accept string) (*http.Request, error) {
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, raw, nil)
	if err != nil {
		return nil, err
	}
	if u.o.Token != "" {
		req.Header.Set("Authorization", "Bearer "+u.o.Token)
		req.Header.Set("Accept", accept)
		req.Header.Set("X-GitHub-Api-Version", "2022-11-28")
	}
	return req, nil
}

// releaseAssets 读最新发布的文件表：文件名 → 文件 API 地址。令牌不对或过期时 GitHub 回 401/404，当作连不上发布页。
func (u *Updater) releaseAssets(ctx context.Context) (map[string]string, error) {
	if err := u.checkURL(u.o.ManifestURL); err != nil {
		return nil, err
	}
	req, err := u.request(ctx, u.o.ManifestURL, acceptRelease)
	if err != nil {
		return nil, err
	}
	resp, err := u.o.Client.Do(req)
	if err != nil {
		return nil, fmt.Errorf("%w: %v", ErrFetch, err)
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("%w: 读最新发布 %s", ErrFetch, resp.Status)
	}
	var rel struct {
		Assets []struct {
			Name string `json:"name"`
			URL  string `json:"url"` // 文件 API 地址（不是浏览器下载地址 browser_download_url：私有仓库那个要登录网页）
		} `json:"assets"`
	}
	if err := json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(&rel); err != nil {
		return nil, fmt.Errorf("%w: 发布信息格式: %v", ErrFetch, err)
	}
	out := make(map[string]string, len(rel.Assets))
	for _, a := range rel.Assets {
		out[a.Name] = a.URL
	}
	return out, nil
}
