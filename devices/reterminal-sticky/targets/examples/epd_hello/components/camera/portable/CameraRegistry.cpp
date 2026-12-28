/*
 * CameraRegistry: see CameraRegistry.h.
 */
#include "CameraRegistry.h"

namespace SnapBadge {

namespace {

std::vector<CameraDriver> &drivers() {
  static std::vector<CameraDriver> list;
  return list;
}

}  // namespace

bool CameraRegistry::add(const CameraDriver &driver) {
  const bool complete = driver.create != nullptr && driver.discover != nullptr
                        && driver.pair != nullptr && driver.watchStart != nullptr
                        && driver.watchStop != nullptr && driver.watchRead != nullptr;
  if (!complete || find(driver.model) != nullptr) {
    return false;
  }
  drivers().push_back(driver);
  return true;
}

const CameraDriver *CameraRegistry::find(uint32_t model) {
  for (const CameraDriver &driver : drivers()) {
    if (driver.model == model) {
      return &driver;
    }
  }
  return nullptr;
}

const std::vector<CameraDriver> &CameraRegistry::all() {
  return drivers();
}

}  // namespace SnapBadge
