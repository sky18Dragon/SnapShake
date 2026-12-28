#include "photo_info.h"

#include <cassert>
#include <cstdio>
#include <string_view>

using namespace snapshake;
using namespace std::literals;

int main() {
  snap_metadata_t m{};
  Position p{};
  auto parse = [&](const std::string &json) {
    parsePhotoInfo(json, m, p);
    resolveCity(p, m);
  };
  // P0 fields, synthetic coordinates. Extra fields must never leak onto paper.
  parse(R"({"errCode":200,"cameraModel":"RICOH GR IV  ","orientation":6,"aspectRatio":"16:9",)"
        R"("av":"5.6","tv":"1.30","sv":"2500","xv":"0.0","focalLength":28,)"
        R"("gpsInfo":"31.230400,121.473700,4.0,2026-12-26T00:00:00,WGS84"})");
  assert(m.city == "上海"sv && m.model == "RICOH GR IV"sv);
  assert(m.orientation == 6 && m.aspect == SNAP_ASPECT_16_9);
  assert(m.exposure == "f/5.6   1/30s   ISO 2500"sv);
  parse(R"({"errCode":200,"orientation":8,"aspectRatio":"4:3","av":"2.8","tv":"1.50","sv":"400","gpsInfo":""})");
  assert(!m.city[0] && !m.model[0] && m.orientation == 8 && m.aspect == SNAP_ASPECT_4_3);
  assert(m.exposure == "f/2.8   1/50s   ISO 400"sv);
  parse(R"({"errCode":200,"aspectRatio":"1:1","tv":"1.40","sv":null})");
  assert(m.exposure == "1/40s"sv && m.aspect == SNAP_ASPECT_1_1);
  parse(R"({"errCode":200,"aspectRatio":"3:2","av":"bad","tv":"1.60","sv":"0"})");
  assert(m.exposure == "1/60s"sv && m.aspect == SNAP_ASPECT_3_2);
  parse(R"({"errCode":200,"tv":"1.0","av":false,"sv":"1600","gpsInfo":"-33.8688,151.2093,0,t,WGS84"})");
  assert(m.exposure == "ISO 1600"sv && m.city == "悉尼"sv);
  for (auto gps : {"","0,0,0,t,WGS84","31.23,121.47,0,t,X","nan,121,0,t,WGS84","31.23,,0,t,WGS84",
                   "31.23,121.47","22.421,114.116,0,t,WGS84","31.23,119,0,t,WGS84"}) {
    parse(std::string(R"({"errCode":200,"gpsInfo":")") + gps + R"("})");
    assert(!m.city[0]);
  }
  for (auto bad : {"", "{", "null", R"({"errCode":400,"orientation":8,"av":"8.0"})",
                   R"({"errCode":200,"av":"foo","tv":"a.2","sv":"auto","orientation":7})"}) {
    parse(bad);
    assert(m.orientation == 1 && !m.city[0] && !m.exposure[0] && !m.model[0] && !m.aspect);
  }
  std::puts("photo_info PASSED");
}
