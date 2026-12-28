// Opt-in test support. Commands are local to a disposable portable run and
// delivered directly to the guest. No desktop input or desktop screenshots.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <rex/filesystem.h>
#include <rex/input/input_system.h>
#include <rex/runtime.h>
#include <rex/ui/presenter.h>

namespace {
using namespace rex;
using namespace rex::input;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
std::atomic<uint16_t> buttons{0};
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
