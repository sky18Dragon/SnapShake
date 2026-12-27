// Host tests for finding and waiting for a new photo, with a scripted camera.
#include "newest_photo.h"
#include "photo_list.h"

#include <cstdio>
#include <utility>
#include <vector>

using namespace snapshake;

namespace {

constexpr uint32_t kLimitMs = 20000;

int s_failures = 0;
#define CHECK(cond) do { if (!(cond)) { s_failures++; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

// Each list request takes `cost` ms and answers with the next script entry;
// the last one repeats. An empty entry is a failed request.
struct FakeCamera {
  std::vector<std::string> script;
  uint32_t cost = 400;
  uint32_t clock = 0;
  size_t reads = 0;

  bool readNewest(SnapBadge::CameraPhoto &out) {
    const std::string &file = script[reads < script.size() ? reads : script.size() - 1];
    reads++;
    clock += cost;
    out = {"100RICOH", file};
    return !file.empty();
  }
};

Newest run(FakeCamera &camera, const std::string &known, std::string &name) {
  SnapBadge::CameraPhoto photo;
  const Newest result = waitForNewest(
      [&](SnapBadge::CameraPhoto &out) { return camera.readNewest(out); }, known, kLimitMs, [&] { return camera.clock; }, [&](uint32_t ms) { camera.clock += ms; }, photo);
  name = photoName(photo);
  return result;
}

using Dirs = std::vector<std::pair<std::string, std::vector<std::string>>>;

// Same layout as the answers of a GR IV.
std::string listJson(const Dirs &dirs) {
  std::string json = "{\n    \"errCode\": 200,\n    \"errMsg\": \"OK\",\n    \"dirs\": [";
  for (size_t d = 0; d < dirs.size(); d++) {
    json += std::string(d ? "," : "") + "\n        {\n            \"name\": \"" + dirs[d].first
            + "\",\n            \"files\": [";
    for (size_t f = 0; f < dirs[d].second.size(); f++) {
      json += std::string(f ? "," : "") + "\n                \"" + dirs[d].second[f] + "\"";
    }
    json += "\n            ]\n        }";
  }
  return json + "\n    ]\n}";
}

std::string newest(const std::string &json) {
  SnapBadge::CameraPhoto photo;
  return newestInList(json, photo) ? photoName(photo) : "none";
}

void testList() {
  CHECK(newest(listJson({{"100RICOH", {"R0000001.JPG", "R0000003.JPG", "R0000002.JPG"}}})) == "100RICOH/R0000003.JPG");
  CHECK(newest(listJson({{"100RICOH", {"R0000001.jpg", "R0000002.DNG"}}})) == "100RICOH/R0000001.jpg");
  // the number restarts in the next folder, whatever the order
  CHECK(newest(listJson({{"100RICOH", {"R0009999.JPG"}}, {"101RICOH", {"R0000001.JPG"}}})) == "101RICOH/R0000001.JPG");
  CHECK(newest(listJson({{"101RICOH", {"R0000001.JPG"}}, {"100RICOH", {"R0009999.JPG"}}})) == "101RICOH/R0000001.JPG");
  CHECK(newest(listJson({{"100RICOH", {"R0000007.JPG"}}, {"101RICOH", {}}})) == "100RICOH/R0000007.JPG");
  CHECK(newest(listJson({{"100RICOH", {}}})) == "none");
  CHECK(newest(listJson({})) == "none");
  CHECK(newest("") == "none");
  CHECK(newest("{\"dirs\":[{\"files\":[\"R0000001.JPG\"],\"name\":\"100RICOH\"}]}") == "none");
  CHECK(newest("{\"dirs\":[{\"name\":\"1\\\"0\",\"files\":[\"A.JPG\"]}]}") == "1\\\"0/A.JPG");

  // every way to cut the text off is noticed
  const std::string json = listJson({{"100RICOH", {"R0000001.JPG", "R0000002.JPG"}}});
  for (size_t length = 0; length < json.size(); length++) {
    CHECK(newest(json.substr(0, length)) == "none");
  }
  CHECK(newest("\"abc\\") == "none");

  // far beyond the 96 KB of the old parser
  std::vector<std::string> many;
  for (int i = 1; i <= 9999; i++) {
    char name[16];
    std::snprintf(name, sizeof(name), "R000%04d.JPG", i);
    many.push_back(name);
  }
  const std::string large = listJson({{"100RICOH", many}});
  CHECK(large.size() > 300 * 1024 && newest(large) == "100RICOH/R0009999.JPG");
}

}  // namespace

int main() {
  testList();
  {
    bool empty;
    SnapBadge::CameraPhoto photo;
    CHECK(!newestInList(listJson({{"100RICOH", {"R0000001.DNG"}}}), photo, &empty) && empty);
    CHECK(!newestInList(listJson({}), photo, &empty) && empty);
    CHECK(!newestInList("{\"dirs\":[", photo, &empty) && !empty);
    CHECK(!newestInList("{\"errCode\":500}", photo, &empty) && !empty);
    CHECK(!newestInList(R"({"errCode":503,"dirs":[]})", photo, &empty) && !empty);
    for (int after : {0, 3, 100}) {
      int read = 0, prompts = 0;
      uint32_t clock = 0;
      const auto result = waitForNewest([&](SnapBadge::CameraPhoto &out) {
        out = {};
        if (read++ >= after) out = {"100RICOH", "A.JPG"};
        return true;
      }, "", kLimitMs, [&] { return clock; }, [&](uint32_t ms) { clock += ms; },
      photo, [&] { ++prompts; });
      CHECK(prompts == (after ? 1 : 0));
      CHECK(result == (after == 100 ? Newest::NoJpeg : Newest::Found));
    }
  }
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
    CHECK(camera.clock >= kUnchangedMs && camera.clock <= kUnchangedMs + camera.cost + kRetryMs);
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
  {  // A single old list followed by a disconnect cannot prove a duplicate.
    FakeCamera camera;
    camera.script = {"R0000001.JPG", ""};
    camera.cost = 5000;
    CHECK(run(camera, "100RICOH/R0000001.JPG", name) == Newest::Failed);
  }
  {  // Slow first response, then the camera finishes writing.
    FakeCamera camera;
    camera.script = {"old.JPG", "new.JPG"};
    camera.cost = 7200;
    CHECK(run(camera, "100RICOH/old.JPG", name) == Newest::Found && camera.reads == 2);
  }
  {
    FakeCamera camera;
    camera.script = {"old.JPG", "", "old.JPG", "new.JPG"};
    camera.cost = 2000;
    CHECK(run(camera, "100RICOH/old.JPG", name) == Newest::Found);
  }
  for (int after : {0, 1, 2}) {
    FakeCamera camera;
    camera.script = {"old.JPG", "new.JPG"};
    SnapBadge::CameraPhoto photo;
    const auto result = waitForNewest([&](auto &out) { return camera.readNewest(out); }, "100RICOH/old.JPG",
        kLimitMs, [&] { return camera.clock; }, [&](uint32_t ms) { camera.clock += ms; }, photo, {},
        [&] { return camera.reads >= static_cast<size_t>(after); });
    CHECK(result == Newest::Cancelled && camera.reads == static_cast<size_t>(after));
  }
  for (uint32_t limit : {0u, 500u, 1000u}) {
    FakeCamera camera;
    camera.script = {"old.JPG"};
    SnapBadge::CameraPhoto photo;
    const auto result = waitForNewest([&](auto &out) { return camera.readNewest(out); }, "100RICOH/old.JPG",
        limit, [&] { return camera.clock; }, [&](uint32_t ms) { camera.clock += ms; }, photo);
    CHECK(result == Newest::Failed && camera.reads == (limit ? 1u : 0u));
  }
  std::puts(s_failures ? "FAILED" : "PASSED");
  return s_failures != 0;
}
