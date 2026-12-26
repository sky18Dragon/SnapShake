// Host tests for waiting on a new photo, with a scripted camera.
#include "newest_photo.h"

#include <cstdio>
#include <vector>

using namespace snapshake;

namespace {

constexpr uint32_t kLimitMs = 20000;

int s_failures = 0;
#define CHECK(cond) do { if (!(cond)) { s_failures++; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

// Each list request takes `cost` ms and answers with the next script entry;
// the last one repeats. An empty entry is a failed request.
struct FakeCamera: SnapBadge::ISelfieApi {
  std::vector<std::string> script;
  uint32_t cost = 200;
  uint32_t clock = 0;
  size_t reads = 0;
  std::string error;

  bool latestPhoto(SnapBadge::CameraPhoto &out) override {
    const std::string &file = script[reads < script.size() ? reads : script.size() - 1];
    reads++;
    clock += cost;
    out = {"100RICOH", file};
    return !file.empty();
  }
  bool checkCamera() override { return true; }
  bool readProps(SnapBadge::SelfieProps &) override { return false; }
  bool setEffect(const std::string &) override { return false; }
  bool setExposure(const std::string &) override { return false; }
  bool focus(uint8_t, uint8_t) override { return false; }
  SnapBadge::SelfieShot shoot(uint8_t, uint8_t, const std::function<bool()> &) override {
    return SnapBadge::SelfieShot::ShootFailed;
  }
  bool downloadPreview(const SnapBadge::CameraPhoto &, uint8_t *, size_t, size_t &) override { return false; }
  const std::string &lastError() const override { return error; }
};

Newest run(FakeCamera &camera, const std::string &known, std::string &name) {
  SnapBadge::CameraPhoto photo;
  const Newest result = waitForNewest(
      camera, known, kLimitMs, [&] { return camera.clock; }, [&](uint32_t ms) { camera.clock += ms; }, photo);
  name = photoName(photo);
  return result;
}

}  // namespace

int main() {
  std::string name;
  {
    FakeCamera camera;
    camera.script = {"R0000002.JPG"};
    CHECK(run(camera, "100RICOH/R0000001.JPG", name) == Newest::Found);
    CHECK(name == "100RICOH/R0000002.JPG" && camera.reads == 1);
  }
  {  // still writing the card: the new file shows up on the third read
    FakeCamera camera;
    camera.script = {"R0000001.JPG", "R0000001.JPG", "R0000002.JPG"};
    CHECK(run(camera, "100RICOH/R0000001.JPG", name) == Newest::Found);
    CHECK(name == "100RICOH/R0000002.JPG" && camera.reads == 3);
  }
  {
    FakeCamera camera;
    camera.script = {"R0000001.JPG"};
    CHECK(run(camera, "100RICOH/R0000001.JPG", name) == Newest::Unchanged);
    CHECK(camera.reads == static_cast<size_t>(kUnchangedReads));
  }
  {  // the first photo ever printed
    FakeCamera camera;
    camera.script = {"R0000001.JPG"};
    CHECK(run(camera, "", name) == Newest::Found);
  }
  {  // no answer for a while, then the new photo
    FakeCamera camera;
    camera.script = {"", "", "R0000002.JPG"};
    camera.cost = 5000;
    CHECK(run(camera, "100RICOH/R0000001.JPG", name) == Newest::Found);
  }
  {  // no answer at all: bounded
    FakeCamera camera;
    camera.script = {""};
    camera.cost = 5000;
    CHECK(run(camera, "", name) == Newest::Failed);
    CHECK(camera.clock <= kLimitMs + camera.cost + kRetryMs);
  }
  {  // the card is still being written when the time is up
    FakeCamera camera;
    camera.script = {"R0000001.JPG", ""};
    camera.cost = 5000;
    CHECK(run(camera, "100RICOH/R0000001.JPG", name) == Newest::Unchanged);
  }
  std::puts(s_failures ? "FAILED" : "PASSED");
  return s_failures != 0;
}
