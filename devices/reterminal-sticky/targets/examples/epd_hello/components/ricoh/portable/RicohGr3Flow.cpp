/*
 * RicohGr3Flow: see RicohGr3Flow.h. Moved from RicohGR3.cpp with its steps and log text
 * unchanged (D-128).
 */
#include "RicohGr3Flow.h"

#include <algorithm>
#include <vector>

namespace SnapBadge {

namespace {

constexpr const char *TAG = "RicohGR3";
using Level = RicohLink::Level;

}  // namespace

bool RicohGr3Flow::securityStep(uint32_t elapsedMs) {
  RicohLink &link = m_Session.link();
  const PasskeyPrompt::Answer answer = m_Prompt.take();
  switch (answer.state) {
    case PasskeyPrompt::State::Entered:
    {
      // The passkey itself is not logged.
      std::string error;
      if (!link.injectPasskey(answer.connection, answer.passkey, error)) {
        m_Session.setError(error);
        return false;
      }
      m_PasskeyInjected = true;
      logf(link, Level::Info, TAG, "security: passkey entered after %lu ms",
           static_cast<unsigned long>(elapsedMs));
      return true;
    }
    case PasskeyPrompt::State::Cancelled:
      m_Session.setError("passkey cancelled");
      return false;
    case PasskeyPrompt::State::Armed:
      // The camera asks right after the security request; it is not on its pairing screen.
      if (elapsedMs >= RicohSession::kPairSecurityWaitMs) {
        m_Session.setError("camera did not ask for a passkey");
        return false;
      }
      return true;
    case PasskeyPrompt::State::Requested:
      if (elapsedMs >= kPasskeyEntryTimeoutMs) {
        m_Session.setError("passkey entry timeout");
        return false;
      }
      return true;
    case PasskeyPrompt::State::Disarmed:  // a reconnect
    case PasskeyPrompt::State::Taken:     // injected: waiting for the camera
      return true;
  }
  return true;
}

bool RicohGr3Flow::readFirmware(std::string &firmware) {
  std::vector<uint8_t> value;
  if (!m_Session.readHandle(m_Session.handles()[GattItem::FirmwareRevision], false, value)) {
    return false;
  }
  firmware.assign(value.begin(), std::find(value.begin(), value.end(), 0));
  if (firmware.empty()) {
    m_Session.setError("empty firmware revision");
    return false;
  }
  return true;
}

bool RicohGr3Flow::discoverHandles(RicohHandles &out) {
  RicohLink &link = m_Session.link();
  std::vector<std::string> services;
  for (const GattLocation &location : RicohGr3::gattLocations()) {
    if (std::find(services.begin(), services.end(), location.service) == services.end()) {
      services.push_back(location.service);
    }
  }
  std::vector<RicohGr3::DiscoveredCharacteristic> found;
  for (const std::string &uuid : services) {
    // Only the services needed (docs/gr3_plan.md 4.2), not the whole table.
    if (!link.discover(uuid, found) && !link.isConnected()) {
      m_Session.setError("BLE lost during discovery");
      return false;
    }
    // A missing service is reported below as the first missing characteristic.
  }
  GattItem missing = GattItem::Count;
  if (!RicohGr3::resolveHandles(found, out, missing)) {
    m_Session.setError("characteristic missing: item " + std::to_string(static_cast<int>(missing)));
    return false;
  }
  return true;
}

bool RicohGr3Flow::prepareHandles(bool pairNew) {
  RicohLink &link = m_Session.link();
  const uint32_t start = link.nowMs();
  std::vector<uint8_t> blob;
  std::string cachedFirmware;
  RicohHandles cached;
  if (!pairNew && m_Store.load(m_Address, blob)
      && RicohGr3::decodeCache(blob.data(), blob.size(), cachedFirmware, cached)) {
    m_Session.handles() = cached;
    std::string firmware;
    if (readFirmware(firmware) && firmware == cachedFirmware) {
      logf(link, Level::Info, TAG, "handles from cache, firmware %s, %lu ms", firmware.c_str(),
           static_cast<unsigned long>(link.nowMs() - start));
      return true;
    }
    if (!link.isConnected()) {
      return false;
    }
    logf(link, Level::Info, TAG, "handle cache stale (firmware %s, now %s): discovering",
         cachedFirmware.c_str(), firmware.empty() ? "unread" : firmware.c_str());
  }
  RicohHandles found;
  if (!discoverHandles(found)) {
    return false;
  }
  m_Session.handles() = found;
  std::string firmware;
  if (!readFirmware(firmware)) {
    return false;
  }
  if (RicohGr3::encodeCache(firmware, m_Session.handles(), blob)) {
    m_Store.save(m_Address, blob);
  } else {
    logf(link, Level::Warn, TAG, "firmware revision \"%s\" not cacheable", firmware.c_str());
  }
  logf(link, Level::Info, TAG, "handles discovered, firmware %s, %lu ms", firmware.c_str(),
       static_cast<unsigned long>(link.nowMs() - start));
  return true;
}

void RicohGr3Flow::staleHandle() {
  m_Store.erase(m_Address);  // the next connect discovers again
}

bool RicohGr3Flow::confirmModel(std::string &model) {
  RicohLink &link = m_Session.link();
  model.clear();
  if (m_Session.readModelName(model) && model.rfind(kModelPrefix, 0) == 0) {
    return true;
  }
  logf(link, Level::Warn, TAG, "model \"%s\" is not a GR III (%s): not saved", model.c_str(),
       m_Session.lastError().c_str());
  link.drop();
  link.deleteBond();
  m_Store.erase(m_Address);
  return false;
}

}  // namespace SnapBadge
