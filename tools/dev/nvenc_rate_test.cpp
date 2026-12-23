// T-R045-4（NVENC 那一半）：推流中改码率的真编码测试（R-045，Sunshine 补丁 live-bitrate）：跑的就是推流进程自己的编码循环 video::encode_run
// 和它的编码器，只把“截屏”换成事先画好的图，把“控制端发来的消息”换成往同一个信箱里放新码率。
// 要回答的事：改完几帧以后帧变小 / 变大、要不要重发关键帧、改一次花多久、出来的码流解得开吗；
// 丢包时控制端会同时要“这几帧作废”和“降码率”，两件事赶在一起，后面的帧会不会还去参考作废的帧；
// 不能在线改的编码器重建以后，屏幕不动时控制端看到的还是原来那张画面。
// 不截屏、不开窗口、不联网：图是显存里的贴图或内存里的一块。由 nvenc_rate_test.py 编译（链接 build/sunshine 里编好的目标文件）和核对。
//
// 用法：nvenc_rate_test nvenc <h264|hevc|av1> <码流输出文件>    硬件编码 3840x2160，63000 -> 40000 -> 20000 -> 63000
//       nvenc_rate_test software <码流输出文件>                  软件编码 1280x720，画面不动，中途改一次码率
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <d3d11.h>
#include <dxgi1_6.h>

#include "src/globals.h"
#include "src/logging.h"
#include "src/nvenc/nvenc_dynamic_factory.h"
#include "src/platform/common.h"
#include "src/video.h"

using namespace std::literals;

namespace video {
  // video.cpp 里的编码循环，没写进头文件：测试要的就是它，照抄签名
  using img_event_t = std::shared_ptr<safe::event_t<std::shared_ptr<platf::img_t>>>;
  void encode_run(int &frame_nr, safe::mail_t mail, img_event_t images, config_t &config, std::shared_ptr<platf::display_t> disp, std::unique_ptr<platf::encode_device_t> encode_device, safe::signal_t &reinit_event, const encoder_t &encoder, void *channel_data);
  std::unique_ptr<platf::encode_device_t> make_encode_device(platf::display_t &disp, const encoder_t &encoder, const config_t &config);
}  // namespace video

namespace {

  constexpr int FPS = 60;
  std::vector<double> reconfigure_us;  // 每次在线改码率花的时间，编码线程写、结束后读

  /// 原样转给真的编码器，只多量一下 set_bitrate 花多久。
  class timed_encoder: public nvenc::nvenc_encoder {
  public:
    std::unique_ptr<nvenc::nvenc_d3d11_interface> real;

    bool create_encoder(const nvenc::nvenc_config &c, const video::config_t &v, const video::sunshine_colorspace_t &s, platf::pix_fmt_e f) override {
      return real->create_encoder(c, v, s, f);
    }

    void destroy_encoder() override {
      real->destroy_encoder();
    }

    nvenc::nvenc_encoded_frame encode_frame(std::uint64_t i, bool idr) override {
      return real->encode_frame(i, idr);
    }

    bool invalidate_ref_frames(std::uint64_t a, std::uint64_t b) override {
      return real->invalidate_ref_frames(a, b);
    }

    bool set_bitrate(int kbps) override {
      const auto t0 = std::chrono::steady_clock::now();
      const bool ok = real->set_bitrate(kbps);
      reconfigure_us.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count());
      return ok;
    }
  };

  /// 事先画好的几张 NV12 贴图：img_t 里只记编号，编码前拷进编码器的输入贴图。
  struct gpu_t {
    ID3D11Device *device = nullptr;
    ID3D11DeviceContext *ctx = nullptr;
    std::vector<ID3D11Texture2D *> pictures;
  };

  struct picture_t: platf::img_t {
    int index = 0;
    std::vector<std::uint8_t> pixels;  // 软件编码用（BGR0）
  };

  class texture_nvenc_device: public platf::nvenc_encode_device_t {
  public:
    explicit texture_nvenc_device(gpu_t &gpu):
        gpu(gpu) {
      encoder.real = nvenc::nvenc_dynamic_factory::get()->create_nvenc_d3d11_native(gpu.device);
      nvenc = &encoder;
    }

    bool init_encoder(const video::config_t &c, const video::sunshine_colorspace_t &s) override {
      return encoder.create_encoder(config::video.nv, c, s, platf::pix_fmt_e::nv12);
    }

    int convert(platf::img_t &img) override {
      gpu.ctx->CopyResource(encoder.real->get_input_texture(), gpu.pictures[static_cast<picture_t &>(img).index]);
      return 0;
    }

    ~texture_nvenc_device() override {
      encoder.destroy_encoder();
    }

  private:
    gpu_t &gpu;
    timed_encoder encoder;
  };

  /// 假的显示器：只给编码循环提供尺寸、占位图和编码设备，从不截屏。
  class fake_display: public platf::display_t {
  public:
    fake_display(int w, int h, gpu_t *gpu):
        gpu(gpu) {
      width = env_width = w;
      height = env_height = h;
    }

    platf::capture_e capture(const push_captured_image_cb_t &, const pull_free_image_cb_t &, bool *) override {
      return platf::capture_e::error;
    }

    std::shared_ptr<platf::img_t> alloc_img() override {
      auto img = std::make_shared<picture_t>();
      img->width = width;
      img->height = height;
      img->pixel_pitch = 4;
      img->row_pitch = width * 4;
      if (!gpu) {
        img->pixels.resize(static_cast<std::size_t>(img->row_pitch) * height);
        img->data = img->pixels.data();
      }
      return img;
    }

    int dummy_img(platf::img_t *) override {
      return 0;  // alloc_img 给的已经全是 0（黑）
    }

    std::unique_ptr<platf::avcodec_encode_device_t> make_avcodec_encode_device(platf::pix_fmt_e) override {
      return std::make_unique<platf::avcodec_encode_device_t>();
    }

    std::unique_ptr<platf::nvenc_encode_device_t> make_nvenc_encode_device(platf::pix_fmt_e) override {
      return std::make_unique<texture_nvenc_device>(*gpu);
    }

  private:
    gpu_t *gpu;
  };

  /// 在 NVIDIA 显卡上建设备，画 8 张图：大块随机亮度加一点噪点，每张都不同，码率给多少就能用多少，给 20 Mbps 也压得进去。
  bool make_gpu(gpu_t &gpu, int w, int h) {
    IDXGIFactory1 *factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_IDXGIFactory1, reinterpret_cast<void **>(&factory)))) {
      return false;
    }
    IDXGIAdapter1 *adapter = nullptr;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i) {
      DXGI_ADAPTER_DESC1 desc;
      adapter->GetDesc1(&desc);
      if (desc.VendorId == 0x10DE) {
        break;
      }
      adapter->Release();
      adapter = nullptr;
    }
    if (!adapter || FAILED(D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &gpu.device, nullptr, &gpu.ctx))) {
      return false;
    }
    std::mt19937 rng {20261222};
    std::vector<std::uint8_t> nv12(static_cast<std::size_t>(w) * h * 3 / 2, 128);
    for (int n = 0; n < 8; ++n) {
      std::vector<int> blocks((w / 64 + 2) * (h / 64 + 2));
      for (auto &b : blocks) {
        b = 60 + static_cast<int>(rng() % 130);
      }
      for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
          nv12[static_cast<std::size_t>(y) * w + x] = static_cast<std::uint8_t>(blocks[(y / 64) * (w / 64 + 2) + x / 64] + static_cast<int>(rng() % 17) - 8);
        }
      }
      D3D11_TEXTURE2D_DESC desc {};
      desc.Width = w;
      desc.Height = h;
      desc.MipLevels = desc.ArraySize = 1;
      desc.Format = DXGI_FORMAT_NV12;
      desc.SampleDesc.Count = 1;
      desc.Usage = D3D11_USAGE_DEFAULT;
      desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      D3D11_SUBRESOURCE_DATA data {nv12.data(), static_cast<UINT>(w), 0};
      ID3D11Texture2D *texture = nullptr;
      if (FAILED(gpu.device->CreateTexture2D(&desc, &data, &texture))) {
        return false;
      }
      gpu.pictures.push_back(texture);
    }
    return true;
  }

  struct packet_info_t {
    std::int64_t frame;
    std::vector<std::uint8_t> data;
    bool idr;
    bool after_invalidation;
  };

  /// 主线程往编码循环里递东西用的几个信箱，和推流时控制线程用的是同一组。
  struct inputs_t {
    video::img_event_t images;
    safe::mail_raw_t::event_t<video::bitrate_t> bitrate;
    safe::mail_raw_t::event_t<std::pair<std::int64_t, std::int64_t>> invalidate;
    std::atomic<int> encoded {0};  ///< 已经出来几个包；第 n 个包的帧号就是 n（从 1 数）
  };

  void write_stream(const std::string &path, const std::vector<packet_info_t> &packets) {
    std::ofstream out(path, std::ios::binary);
    for (const auto &p : packets) {
      out.write(reinterpret_cast<const char *>(p.data.data()), static_cast<std::streamsize>(p.data.size()));
    }
  }

  /// 把编码循环跑起来：script 在主线程里按时间放图、放新码率，跑完停下来。返回按顺序出来的包。
  std::vector<packet_info_t> run(const video::encoder_t &encoder, std::shared_ptr<platf::display_t> disp, video::config_t config, const std::function<void(inputs_t &)> &script) {
    auto mail = std::make_shared<safe::mail_raw_t>();
    auto packets = mail::man->queue<video::packet_t>(mail::video_packets);
    inputs_t in {std::make_shared<video::img_event_t::element_type>(), mail->event<video::bitrate_t>(mail::bitrate), mail->event<std::pair<std::int64_t, std::int64_t>>(mail::invalidate_ref_frames)};
    std::vector<packet_info_t> seen;

    std::thread sink([&] {
      while (auto packet = packets->pop()) {
        seen.push_back({packet->frame_index(), {packet->data(), packet->data() + packet->data_size()}, packet->is_idr(), packet->after_ref_frame_invalidation});
        ++in.encoded;
      }
    });
    std::thread loop([&] {
      safe::signal_t reinit;
      int frame_nr = 1;
      auto device = video::make_encode_device(*disp, encoder, config);
      video::encode_run(frame_nr, mail, in.images, config, disp, std::move(device), reinit, encoder, nullptr);
    });
    script(in);
    in.images->stop();
    loop.join();
    std::this_thread::sleep_for(300ms);  // 编码器在另一个线程里拆，等它拆完再退出
    packets->stop();
    sink.join();
    return seen;
  }

  int run_nvenc(const std::string &codec, const std::string &out_path) {
    constexpr int W = 3840;
    constexpr int H = 2160;
    static gpu_t gpu;
    if (!make_gpu(gpu, W, H)) {
      std::puts("SKIP 没有 NVIDIA 显卡");
      return 3;
    }
    video::config_t config {W, H, FPS, 0, 63000, 1, 0, 1, codec == "av1" ? 2 : codec == "hevc" ? 1 : 0, 0, 0, 0, 80000};
    auto disp = std::make_shared<fake_display>(W, H, &gpu);

    const std::vector<int> phases {63000, 40000, 20000, 63000};
    std::vector<int> first_frame;  // 每一段从第几个包开始（放新码率时已经出来的包数）
    const auto seen = run(video::nvenc, disp, config, [&](inputs_t &in) {
      std::vector<std::shared_ptr<picture_t>> pictures;
      for (int i = 0; i < static_cast<int>(gpu.pictures.size()); ++i) {
        auto p = std::make_shared<picture_t>();
        p->index = i;
        pictures.push_back(p);
      }
      auto next = std::chrono::steady_clock::now();
      int n = 0;
      for (std::size_t phase = 0; phase < phases.size(); ++phase) {
        first_frame.push_back(in.encoded);
        if (phase > 0) {
          // 同时说最近两帧丢了：真丢包时就是这样，作废参考帧和改码率前后脚到
          in.invalidate->raise(std::pair<std::int64_t, std::int64_t> {in.encoded - 1, in.encoded});
          in.bitrate->raise(video::bitrate_t {phases[phase], phases[phase]});
        }
        for (int i = 0; i < 2 * FPS; ++i) {
          std::this_thread::sleep_until(next += std::chrono::microseconds(1000000 / FPS));
          in.images->raise(std::static_pointer_cast<platf::img_t>(pictures[n++ % pictures.size()]));
        }
      }
    });

    // 两份码流：一份完整；一份把说丢了的帧（作废的第一帧起，到带“已作废”标记的那帧之前）真的去掉，
    // 解码器还能一路解下去，才说明改码率没把作废标记冲掉
    write_stream(out_path, seen);
    std::vector<packet_info_t> lossy = seen;
    std::size_t lost = 0;
    for (std::size_t phase = phases.size() - 1; phase > 0; --phase) {
      const auto begin = lossy.begin() + first_frame[phase] - 2;
      const auto end = std::find_if(begin, lossy.end(), [](const auto &p) { return p.after_invalidation; });
      lost += static_cast<std::size_t>(end - begin);
      lossy.erase(begin, end);
    }
    write_stream(out_path + ".lossy", lossy);
    // 反例：没报作废就少一帧。解码器得报错，上面那份“去掉丢的帧还能解”才算数
    std::vector<packet_info_t> broken = seen;
    broken.erase(broken.begin() + first_frame[1] + FPS);
    write_stream(out_path + ".broken", broken);

    // 各家编码器在同一个码率下出来的帧大小和配额差多少不一样（H.264 对着满屏变化会超，AV1 会欠），和改码率无关：
    // 用第一段（建编码器时就定好的码率）量出这个比例，后面几段按同样的比例算“应该多大”。
    double ratio = 1;
    int failures = 0;
    for (std::size_t phase = 0; phase < phases.size(); ++phase) {
      const std::size_t begin = first_frame[phase];
      const std::size_t end = phase + 1 < phases.size() ? first_frame[phase + 1] : seen.size();
      const double budget = phases[phase] * 1000. / 8 / FPS;
      const auto average = [&](std::size_t from) {
        double sum = 0;
        for (std::size_t i = from; i < end; ++i) {
          sum += static_cast<double>(seen[i].data.size());
        }
        return sum / static_cast<double>(end - from);
      };
      const double steady = average(begin + (end - begin) / 2);  // 后半段，早就稳了
      if (phase == 0) {
        ratio = steady / budget;
      }
      const double expected = budget * ratio;
      std::size_t follow = 0;  // 改完以后第几帧起大小到位（离应有的大小不到 20%）
      while (begin + follow < end && std::abs(static_cast<double>(seen[begin + follow].data.size()) - expected) > expected * 0.2) {
        ++follow;
      }
      std::size_t largest = 0;
      std::string idrs;
      for (std::size_t i = begin; i < end; ++i) {
        if (i >= begin + follow) {
          largest = std::max(largest, seen[i].data.size());
        }
        if (seen[i].idr) {
          idrs += " " + std::to_string(i - begin);
        }
      }
      std::printf("PHASE %d kbps frames=%zu budget=%.0f expected=%.0f avg=%.0f max=%zu follow_frames=%zu idr=[%s ]\n", phases[phase], end - begin, budget, expected, steady, largest, follow, idrs.c_str());
      if (std::abs(steady - expected) > expected * 0.2 || (phase > 0 && follow > 5)) {
        ++failures;
      }
    }
    for (double us : reconfigure_us) {
      std::printf("RECONFIGURE_US %.0f\n", us);
    }
    if (reconfigure_us.size() != phases.size() - 1) {
      ++failures;
    }
    std::printf("PACKETS %zu\nLOST %zu\nFAILURES %d\n", seen.size(), lost, failures);
    return failures ? 1 : 0;
  }

  int run_software(const std::string &out_path) {
    constexpr int W = 1280;
    constexpr int H = 720;
    video::software.h264.capabilities.set();  // 平时由开机时的探测填，这里直接说“都行”
    video::config_t config {W, H, FPS, 0, 8000, 1, 0, 1, 0, 0, 0, 0, 10000};
    auto disp = std::make_shared<fake_display>(W, H, nullptr);
    int changed_at = 0;
    const auto seen = run(video::software, disp, config, [&](inputs_t &in) {
      auto gray = std::static_pointer_cast<picture_t>(disp->alloc_img());
      std::fill(gray->pixels.begin(), gray->pixels.end(), std::uint8_t {180});
      in.images->raise(std::static_pointer_cast<platf::img_t>(gray));  // 只来一张，之后屏幕不动
      std::this_thread::sleep_for(700ms);
      changed_at = in.encoded;
      in.bitrate->raise(video::bitrate_t {5000, 4000});
      std::this_thread::sleep_for(700ms);
    });
    write_stream(out_path, seen);
    std::string idrs;
    for (std::size_t i = 0; i < seen.size(); ++i) {
      if (seen[i].idr) {
        idrs += " " + std::to_string(i);
      }
    }
    std::printf("CHANGED_AT %d\nIDR%s\nPACKETS %zu\n", changed_at, idrs.c_str(), seen.size());
    return seen.size() > static_cast<std::size_t>(changed_at) + 5 ? 0 : 1;
  }

}  // namespace

int main(int argc, char **argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  const std::string log = std::string(argv[argc - 1]) + ".log";
  auto log_guard = logging::init(2, log);
  mail::man = std::make_shared<safe::mail_raw_t>();
  int code = 2;
  if (mode == "nvenc" && argc == 4) {
    code = run_nvenc(argv[2], argv[3]);
  } else if (mode == "software" && argc == 3) {
    code = run_software(argv[2]);
  }
  std::fflush(stdout);
  logging::log_flush();
  std::_Exit(code);  // 不走 Sunshine 的全局析构：没经过它的 main，里面的线程和队列没按顺序起过
}
