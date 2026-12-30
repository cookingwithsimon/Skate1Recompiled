// Opt-in test support. Commands are local to a disposable portable run and
// delivered directly to the guest. No desktop input or desktop screenshots.
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <rex/filesystem.h>
#include <rex/input/input_system.h>
#include <rex/runtime.h>
#include <rex/ui/presenter.h>
#include <rex/hook.h>
#include "generated/default/skate1_init.h"

namespace {
using namespace rex;
using namespace rex::input;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
std::atomic<uint16_t> buttons{0};
std::atomic<Clock::duration::rep> stick_start{0};
thread_local int stick_ms = -1;
std::atomic<bool> request_cover{false};
std::atomic<bool> awaiting_cover{false};
fs::path root;
ui::Presenter* presenter = nullptr;

class TestPad final : public InputDriver {
 public:
  TestPad() : InputDriver(nullptr, 0) {}
  X_STATUS Setup() override { return X_STATUS_SUCCESS; }
  void EnumerateDevices(std::vector<DeviceInfo>& out) override {
    DeviceInfo pad;
    pad.id = static_cast<DeviceId>(0x534b41544531ULL);
    pad.synthetic = true;
    pad.name = "Skate 1 playtest";
    out.push_back(pad);
  }
  X_RESULT GetDeviceState(DeviceId, X_INPUT_STATE* out) override {
    *out = {};
    out->gamepad.buttons = buttons.load();
    stick_ms = -1;
    const auto start = Clock::duration(stick_start.load());
    const auto elapsed = Clock::now().time_since_epoch() - start;
    if (start.count() && elapsed < std::chrono::seconds(10)) {
      stick_ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
      const int phase = stick_ms % 500;
      out->gamepad.thumb_ry = stick_ms < 5000 || phase < 250 ? -32768 : phase < 330 ? 32767 : 0;
    }
    return X_ERROR_SUCCESS;
  }
  X_RESULT GetDeviceCapabilities(DeviceId, uint32_t, X_INPUT_CAPABILITIES* out) override {
    *out = {};
    out->type = out->sub_type = 1;
    out->gamepad.buttons = 0xffff;
    return X_ERROR_SUCCESS;
  }
  X_RESULT SetDeviceVibration(DeviceId, X_INPUT_VIBRATION*) override { return X_ERROR_SUCCESS; }
  X_RESULT GetDeviceKeystroke(DeviceId, uint32_t, X_INPUT_KEYSTROKE*) override {
    return X_ERROR_EMPTY;
  }
};
}  // namespace

void Skate1StartPlaytest(rex::Runtime* runtime) {
  root = rex::filesystem::GetExecutableFolder();
  if (!fs::exists(root / "portable.txt") || !fs::exists(root / "playtest.txt")) return;
  auto* input = static_cast<InputSystem*>(runtime->input_system());
  if (!input || !runtime->graphics_system()) return;
  input->AddDriver(std::make_unique<TestPad>());
  presenter = runtime->graphics_system()->presenter();
}

void Skate1PlaytestFrame() {
  if (!presenter) return;
  static Clock::time_point release, next_poll;
  const auto now = Clock::now();
  if (now < next_poll) return;
  next_poll = now + std::chrono::milliseconds(40);
  if (now >= release) buttons.store(0);
  std::error_code ec;
  const auto command = root / "playtest.cmd.txt";
  if (!fs::exists(command, ec)) return;
  unsigned mask = 0, duration = 0;
  std::ifstream request(command);
  if (!(request >> mask >> duration)) return;
  request.close();
  if (!fs::remove(command, ec)) return;
  if (mask == 65537) {
    stick_start.store(now.time_since_epoch().count());
    return;
  }
  if (mask == 65536) {
    request_cover.store(true);
    return;
  }
  if (mask != 0) {
    buttons.store(static_cast<uint16_t>(mask));
    release = now + std::chrono::milliseconds(std::min(duration, 3000u));
    return;
  }
  ui::RawImage image;
  if (!presenter->CaptureGuestOutput(image)) return;
  std::ofstream ppm(root / "frame.tmp", std::ios::binary);
  ppm << "P6\n" << image.width << " " << image.height << "\n255\n";
  std::vector<char> row(image.width * 3);
  for (unsigned y = 0; y < image.height; ++y) {
    const auto* src = image.data.data() + y * image.stride;
    for (unsigned x = 0; x < image.width; ++x) {
      std::copy_n(src + x * 4, 3, row.data() + x * 3);
    }
    ppm.write(row.data(), row.size());
  }
  ppm.close();
  if (ppm) fs::rename(root / "frame.tmp", root / "frame.ppm", ec);
}

// Check the guest's four right-stick channels after its deadzone conversion.
REX_HOOK_RAW(sub_82BC3BF0) {
  const auto output = ctx.r6.u32;
  const auto axes = ctx.r5.u32;
  const int ms = stick_ms;
  stick_ms = -1;
  __imp__sub_82BC3BF0(ctx, base);
  if (ms < 0) return;
  REXLOG_INFO("Stick test {} {} {} {:.3f} {:.3f} {:.3f} {:.3f}", ms,
              int16_t(axes >> 16), int16_t(axes),
              std::bit_cast<float>(REX_LOAD_U32(output + 80)),
              std::bit_cast<float>(REX_LOAD_U32(output + 84)),
              std::bit_cast<float>(REX_LOAD_U32(output + 88)),
              std::bit_cast<float>(REX_LOAD_U32(output + 92)));
}

// Exercise the magazine path of the guest's photo request in a disposable
// profile. The normal challenge caller (0x8236B268) also advances career
// progress. Here we only request an image in an empty cover slot.
void Skate1TestCover(PPCContext& ctx, uint8_t* base) {
  if (!request_cover.exchange(false)) return;
  const auto object = ctx.r3.u32;
  const uint32_t album = REX_LOAD_U32(0x830FCE9C);
  if (!album || object != REX_LOAD_U32(0x830FCEA4) ||
      REX_LOAD_U32(object + 20) || !REX_LOAD_U8(object + 156) ||
      REX_LOAD_U8(object + 113) || REX_LOAD_U8(object + 114) ||
      !REX_LOAD_U32(album + 18640) || REX_LOAD_U32(album + 18644)) {
    REXLOG_WARN("Cover test needs an idle camera and an empty first slot, album {:08X}", album);
    return;
  }
  PPCContext call = ctx;
  call.r4.u64 = 0;
  call.r5.u64 = 1;
  call.r6.u64 = 0;
  awaiting_cover = true;
  sub_8232CF68(call, base);
  REXLOG_INFO("Requested test magazine cover");
}

REX_HOOK_RAW(sub_8232D9D0) {
  const auto slot = REX_LOAD_U32(ctx.r3.u32 + 416);
  __imp__sub_8232D9D0(ctx, base);
  if (slot != 0 || !awaiting_cover.exchange(false)) return;
  const auto record = REX_LOAD_U32(0x830FCE9C) + 18640 + 8 * slot;
  const auto ptr = REX_LOAD_U32(record);
  const auto size = REX_LOAD_U32(record + 4);
  REXLOG_INFO("Cover test slot {} size {}", slot, size);
  if (ptr && size && size <= 76800) {
    std::ofstream file(root / "cover.tmp", std::ios::binary);
    file.write(reinterpret_cast<const char*>(REX_RAW_ADDR(ptr)), size);
    file.close();
    std::error_code ec;
    if (file) fs::rename(root / "cover.tmp", root / "cover-0.jpg", ec);
  }
}
