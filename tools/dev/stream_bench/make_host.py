"""做台架版推流进程：只换两个目标文件，别的都用正式构建（build/sunshine）的产物，编出 build/stream_bench/sunshine.exe。
1. display_vram.cpp 的副本：Windows.Graphics.Capture 那条路改成合成画面（不截屏，MD_SCENE 定内容）；
2. meridiandesk_host.cpp 的副本：开流时不补那一下鼠标移动（有人正在用这台电脑）。
由 run.py 调用；先要有正式构建（tools/build/sunshine.sh）。
"""
import os
import re
import subprocess
import sys
from pathlib import Path

R = Path(__file__).resolve().parents[3]
B = R / "build" / "stream_bench"
BUILD = R / "build" / "sunshine"
(B / "src").mkdir(parents=True, exist_ok=True)

SCENE = r'''
  // —— 台架：合成画面 ——
  namespace bench {
    struct part_t { char kind; double secs; };
    struct state_t {
      ID3D11Device *dev = nullptr;
      texture2d_t noise, text;
      std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
      long long last = -1;
      int ox = 0, oy = 0;
      std::vector<part_t> parts;
      double total = 0;
    };
    inline state_t &st() { static state_t s; return s; }
    constexpr int pad = 512;
    inline const std::vector<uint32_t> &pixels(int w, int h, bool text) {
      static std::vector<uint32_t> n, t;
      auto &v = text ? t : n;
      if (v.size() == (size_t) w * h) return v;
      v.resize((size_t) w * h);
      uint32_t s = 2463534242u;
      auto rnd = [&s] { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; };
      if (text) {
        std::fill(v.begin(), v.end(), 0xFFF8F8F8u);
        for (int y = 4; y + 16 < h; y += 22) {
          for (int x = 40; x < w - 40;) {
            int len = 2 + rnd() % 9;
            for (int c = 0; c < len && x < w - 40; ++c, x += 10) {
              uint32_t g = rnd();
              for (int yy = 0; yy < 14; ++yy) for (int xx = 0; xx < 8; ++xx) if ((g >> ((yy / 2 * 4 + xx / 2) % 29)) & 1) v[(size_t) (y + yy) * w + x + xx] = 0xFF202428u;
            }
            x += 10;
            if (rnd() % 40 == 0) break;
          }
        }
      } else {
        for (int o = 0, cell = 64; o < 3; ++o, cell /= 4) {
          int cw = w / cell + 2, ch = h / cell + 2;
          std::vector<uint8_t> g((size_t) cw * ch * 3);
          for (auto &b : g) b = (uint8_t) (rnd() >> 24);
          int amp = o == 0 ? 60 : o == 1 ? 28 : 12;  // 百分比：大块为主，细节越来越弱，像视频画面而不是雪花点
          for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const uint8_t *q = &g[((size_t) (y / cell) * cw + x / cell) * 3];
            uint32_t &p = v[(size_t) y * w + x];
            uint32_t r = (p >> 16 & 255) + q[0] * amp / 100, gg = (p >> 8 & 255) + q[1] * amp / 100, b = (p & 255) + q[2] * amp / 100;
            p = 0xFF000000u | std::min(r, 255u) << 16 | std::min(gg, 255u) << 8 | std::min(b, 255u);
          }
        }
      }
      return v;
    }
    inline bool make(ID3D11Device *dev, int w, int h) {
      auto &s = st();
      s.dev = dev;
      for (int k = 0; k < 2; ++k) {
        auto &px = pixels(w + pad, h + pad, k);
        D3D11_TEXTURE2D_DESC d {};
        d.Width = w + pad, d.Height = h + pad, d.MipLevels = d.ArraySize = 1, d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1, d.Usage = D3D11_USAGE_DEFAULT, d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA i {px.data(), (UINT) (w + pad) * 4, 0};
        if (FAILED(dev->CreateTexture2D(&d, &i, k ? &s.text : &s.noise))) return false;
      }
      if (s.parts.empty()) {
        const char *e = std::getenv("MD_SCENE");  // 例：s5,t10,v15 = 静止 5 秒、滚文字 10 秒、整屏大动 15 秒，循环
        for (const char *p = e ? e : "v1000"; *p;) {
          char k = *p++;
          char *q;
          double x = std::strtod(p, &q);
          s.parts.push_back({k, x});
          s.total += x;
          p = *q == ',' ? q + 1 : q;
        }
      }
      return true;
    }
  }  // namespace bench

  capture_e display_wgc_vram_t::snapshot(const pull_free_image_cb_t &pull_free_image_cb, std::shared_ptr<platf::img_t> &img_out, std::chrono::milliseconds timeout, bool cursor_visible) {
    using namespace std::chrono;
    auto &s = bench::st();
    const auto deadline = steady_clock::now() + timeout;
    long long k;
    char kind = 's';
    for (;;) {
      k = (long long) (duration<double>(steady_clock::now() - s.start).count() * 60);
      if (k > s.last) {
        double t = std::fmod(k / 60.0, s.total);
        for (auto &p : s.parts) { kind = p.kind; if (t < p.secs) break; t -= p.secs; }
        s.last = k;
        if (kind != 's' || k % 30 == 0) break;  // 静止时只有半秒一次的光标闪
        continue;
      }
      auto next = s.start + duration_cast<steady_clock::duration>(duration<double>((s.last + 1) / 60.0));
      if (next > deadline) {
        if (timeout.count()) std::this_thread::sleep_until(deadline);
        return capture_e::timeout;
      }
      timer->sleep_for(next - steady_clock::now());
    }
    std::shared_ptr<platf::img_t> img;
    if (!pull_free_image_cb(img)) return capture_e::interrupted;
    auto d3d_img = std::static_pointer_cast<img_d3d_t>(img);
    d3d_img->blank = false;
    if (complete_img(d3d_img.get(), false)) return capture_e::error;
    texture_lock_helper lock_helper(d3d_img->capture_mutex.get());
    if (!lock_helper.lock()) return capture_e::error;
    ID3D11Texture2D *src = s.text.get();
    if (kind == 'v') {
      static uint32_t r = 88172645;
      r ^= r << 13, r ^= r >> 17, r ^= r << 5;
      s.ox = r % 500, s.oy = (r >> 12) % 500;  // 每帧和上一帧对不上：编码器只能按上限给
      src = s.noise.get();
    } else if (kind == 'p') {
      s.ox = (int) (k * 7 % 500), s.oy = (int) (k * 3 % 500);
      src = s.noise.get();
    } else if (kind == 't') {
      s.ox = 0, s.oy = (int) (k * 12 % 484);
    } else {
      s.ox = 0, s.oy = 0;
    }
    D3D11_BOX box {(UINT) s.ox, (UINT) s.oy, 0, (UINT) (s.ox + width_before_rotation), (UINT) (s.oy + height_before_rotation), 1};
    device_ctx->CopySubresourceRegion(d3d_img->capture_texture.get(), 0, 0, 0, 0, src, 0, &box);
    if (kind == 's' && k / 30 % 2) {
      D3D11_BOX c {600, 600, 0, 616, 632, 1};
      device_ctx->CopySubresourceRegion(d3d_img->capture_texture.get(), 0, 300, 300, 0, s.noise.get(), 0, &c);
    }
    img_out = img;
    img_out->frame_timestamp = s.start + duration_cast<steady_clock::duration>(duration<double>(k / 60.0));
    return capture_e::ok;
  }

  capture_e display_wgc_vram_t::release_snapshot() { return capture_e::ok; }

  int display_wgc_vram_t::init(const ::video::config_t &config, const std::string &display_name) {
    if (display_base_t::init(config, display_name)) return -1;
    capture_format = DXGI_FORMAT_B8G8R8A8_UNORM;
    return bench::make(device.get(), width_before_rotation, height_before_rotation) ? 0 : -1;
  }

'''
v = (R / "upstream/sunshine/src/platform/windows/display_vram.cpp").read_text(encoding="utf-8")
a = v.index("  /**\n   * Get the next frame from the Windows.Graphics.Capture API")
z = v.index("  std::shared_ptr<platf::img_t> display_vram_t::alloc_img()")
(B / "src/display_vram.cpp").write_text("#include <cmath>\n#include <cstdlib>\n#include <thread>\n" + v[:a] + SCENE + v[z:], encoding="utf-8", newline="\n")
h = (R / "src/host/meridiandesk_host.cpp").read_text(encoding="utf-8")
assert h.count("SendInput(1, &in, sizeof(in));") == 1
(B / "src/meridiandesk_host.cpp").write_text(h.replace("SendInput(1, &in, sizeof(in));", "(void) in;"), encoding="utf-8", newline="\n")

env = dict(os.environ, PATH=r"C:\msys64\ucrt64\bin;" + os.environ["PATH"])
cmds = subprocess.run([r"C:\msys64\ucrt64\bin\ninja.exe", "-t", "commands", "sunshine.exe"], cwd=BUILD, env=env, check=True,
                      capture_output=True, encoding="utf-8", errors="replace").stdout.splitlines()
objs = {}
procs = []
for name, incs in (("display_vram.cpp", ["upstream/sunshine/src/platform/windows"]), ("meridiandesk_host.cpp", ["src/host"])):
    line = next(l for l in cmds if re.search(r"[\\/]" + re.escape(name) + r"\.obj\b.* -c ", l))
    obj = re.search(r"-o (\S+" + re.escape(name) + r"\.obj)", line).group(1)
    out = B / f"src/{name}.obj"
    line = line.replace("-o " + obj, "-o " + str(out).replace("\\", "/"))
    line = re.sub(r"-c \S+$", "-c " + str(B / "src" / name).replace("\\", "/"), line.strip())
    line = re.sub(r" -MD -MT \S+ -MF \S+", "", line)
    line += "".join(f" -I{R}/{i}" for i in incs)
    objs[obj.replace("/", "\\")] = str(out).replace("\\", "/")
    f = B / f"src/{name}.rsp"
    exe, args = line.split(" ", 1)
    f.write_text(re.sub(r"\\(?![\"])", "/", args), encoding="utf-8")
    procs.append((name, subprocess.Popen([exe, "@" + str(f)], cwd=BUILD, env=env)))
for n, p in procs:
    if p.wait():
        sys.exit(f"{n} 没编过")
# 链接用的清单在 build.ninja 里（ninja 链完会删掉 .rsp）
nin = (BUILD / "build.ninja").read_text(encoding="utf-8", errors="replace")
blk = nin[re.search(r"^build sunshine\.exe\b", nin, re.M).start():]
blk = blk[:blk.index("\n\n")]
ins = re.search(r"^build sunshine\.exe[^:]*: \S+ (.*?)(?: \| | \|\| |$)", blk.replace("$\n", ""), re.M).group(1).replace("$:", ":")
libs = re.search(r"^  LINK_LIBRARIES = (.*)$", blk, re.M).group(1).replace("$:", ":")
for o, n in objs.items():
    k = o.replace("\\", "/")
    if k in ins or o in ins:
        ins = ins.replace(k, n).replace(o, n)
    else:
        ins = n + " " + ins  # 在静态库里：排在库前面，库里那份就不会被拉进来
rsp = B / "src/link.rsp"
rsp.write_text((ins + " " + libs).replace("\\", "/"), encoding="utf-8")
out = B / "sunshine.exe"
r = subprocess.run([r"C:\msys64\ucrt64\bin\c++.exe", "-O3", "-DNDEBUG", "-static", "-Wl,--gc-sections", "@" + str(rsp), "-o", str(out)], cwd=BUILD, env=env)
sys.exit(r.returncode)
