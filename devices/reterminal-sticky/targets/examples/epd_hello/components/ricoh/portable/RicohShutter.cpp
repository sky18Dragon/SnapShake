/*
 * RicohShutter: see RicohShutter.h. The flow was the connection service's shoot(),
 * release_and_measure() and settle_drive_restore() (D-019, D-102); steps, timings and log
 * text are unchanged, only the log tag is now Ricoh. Clock and waits go through the
 * session's RicohLink (D-128).
 */
#include "RicohShutter.h"

#include <string>

namespace SnapBadge {

namespace {

constexpr const char *TAG = "Ricoh";
using Level = RicohLink::Level;

// The user's drive mode still owed to a camera: the link dropped before it was put back (M3
// test: the camera ended the link 0.6 s into a 2 s self-timer shot). Keyed by address so a
// re-paired camera (a new object) still gets it. RAM only: lost if the badge restarts.
struct OwedRestore {
  bool pending = false;
  uint64_t address = 0;
  RicohGr4::DriveMode mode;
};

OwedRestore owedRestore;  // control task only

}  // namespace

void RicohShutter::clearOwed() {
  owedRestore = OwedRestore {};
}

bool RicohShutter::settleOwed() {
  if (!owedRestore.pending || owedRestore.address != m_Address) {
    return true;
  }
  if (!m_Session.writeDriveMode(owedRestore.mode)) {
    logf(m_Session.link(), Level::Error, TAG, "owed drive mode restore failed: %s",
         m_Session.lastError().c_str());
    return false;
  }
  owedRestore.pending = false;
  logf(m_Session.link(), Level::Info, TAG, "owed drive mode 0x%02X restored",
       owedRestore.mode.driveMode);
  return true;
}

bool RicohShutter::releaseAndMeasure(uint32_t timerMs, ShotTiming &timing) {
  const uint32_t timeoutMs = timerMs + kReceiptMs;
  RicohLink &link = m_Session.link();
  const uint32_t baseSequence = m_Session.lastCaptureEvent().sequence;
  const uint32_t start = link.nowMs();
  if (!m_Session.sendOperation(RicohGr4::OperationCode::Start, RicohGr4::OperationParameter::Af)) {
    return false;
  }
  timing.ackMs = link.nowMs() - start;
  uint32_t seen = baseSequence;
  while (link.nowMs() - start < timeoutMs) {
    const auto event = m_Session.lastCaptureEvent();
    if (event.sequence != seen) {
      const uint32_t skipped = event.sequence - seen - 1;
      seen = event.sequence;
      timing.notifyCount = event.sequence - baseSequence;
      const int32_t at = static_cast<int32_t>(event.timeMs - start);
      logf(link, Level::Info, TAG, "capture notify +%ldms capturing=%d countdown=%u%s",
           static_cast<long>(at), event.status.capturing ? 1 : 0,
           static_cast<unsigned>(event.status.countdown), skipped > 0 ? " (coalesced)" : "");
      if (event.status.countdown > 0 && timing.countdownMs < 0) {
        timing.countdownMs = at;
      }
      if (event.status.capturing && timing.captureMs < 0) {
        timing.captureMs = at;
      }
      // On the new 10 s path, skipped events may all be countdown ticks.
      // Require a positive capture status before allowing the rest of a scene.
      const bool captureSeen = timing.captureMs >= 0 || (timerMs != kSelfTimer10sMs && skipped > 0);
      if (!event.status.capturing && event.status.countdown == 0 && captureSeen) {
        if (timing.captureMs < 0) {
          timing.captureMs = at;  // 1 -> 0 arrived between two polls
        }
        timing.doneMs = at;
        return true;
      }
    }
    link.sleepMs(kPollMs);
  }
  return true;  // request accepted; the caller reports the missing receipt
}

ShotResult RicohShutter::shoot(ShotMode mode,
                               const std::function<void()> &onReleasing,
                               const std::function<bool()> &allowed) {
  ShotResult result;
  // A scene never settles an earlier session's debt automatically.
  if (allowed ? (!allowed() || (owedRestore.pending && owedRestore.address == m_Address))
              : !settleOwed()) {
    result.error = ShotResult::Error::OwedRestoreFailed;
    return result;
  }
  RicohLink &link = m_Session.link();
  if (allowed) {
    RicohGr4::PowerState power = RicohGr4::PowerState::Unknown;
    if (!m_Session.readPowerState(power) || power != RicohGr4::PowerState::On || !allowed()) {
      result.error = ShotResult::Error::DriveReadFailed;
      return result;
    }
  }
  RicohGr4::DriveMode original;
  if (!m_Session.readDriveMode(original)) {
    logf(link, Level::Error, TAG, "drive mode read: %s", m_Session.lastError().c_str());
    result.error = ShotResult::Error::DriveReadFailed;
    return result;
  }
  uint32_t timerMs = 0;
  RicohGr4::DriveMode wanted = original;
  switch (mode) {
    case ShotMode::Single:
      wanted.driveMode = RicohGr4::kDriveSingle;
      break;
    case ShotMode::CameraTimer2s:
      wanted.driveMode = RicohGr4::kDriveSingleSelf2s;
      timerMs = kSelfTimer2sMs;
      break;
    case ShotMode::CameraTimer10s:
      wanted.driveMode = RicohGr4::kDriveSingleSelf10s;
      timerMs = kSelfTimer10sMs;
      break;
  }
  result.driveChanged = wanted.driveMode != original.driveMode;
  if (result.driveChanged && allowed && !allowed()) {
    result.error = ShotResult::Error::DriveWriteFailed;
    return result;
  }
  const bool written = !result.driveChanged || m_Session.writeDriveMode(wanted);
  const bool verifyDrive = mode == ShotMode::CameraTimer10s && result.driveChanged;
  if (!written) {
    logf(link, Level::Error, TAG, "drive mode write: %s", m_Session.lastError().c_str());
    result.error = ShotResult::Error::DriveWriteFailed;
    if (!verifyDrive)
      return result;
    // A partial 10 s write can change the drive even when setting the timer failed.
    // Never release in this case. Check whether the original mode needs restoring.
  }
  // A revoked scene stops the shot, not the clean-up (D-145): putting the user's drive mode
  // back only needs the link, so a cancel never leaves the camera on its self-timer.
  const auto permitted = [&] { return !allowed || allowed(); };
  const auto linked = [&] { return link.isConnected(); };
  const auto verified = [&](const RicohGr4::DriveMode &expected, bool restoring) {
    if (!verifyDrive)
      return true;
    RicohGr4::DriveMode actual;
    return (restoring ? linked() : permitted()) && m_Session.readDriveMode(actual)
           && actual.driveMode == expected.driveMode;
  };
  const bool ready = written && verified(wanted, false);
  bool released = false;
  if (ready && permitted()) {
    if (onReleasing)
      onReleasing();
    result.releaseAtMs = link.nowMs();
    released = permitted() && releaseAndMeasure(timerMs, result.timing);
  }
  const std::string releaseError = released ? std::string() : m_Session.lastError();
  result.restored = !result.driveChanged || (!written && verified(original, true))
                    || (linked() && m_Session.writeDriveMode(original) && verified(original, true));
  if (!result.restored) {
    logf(link, Level::Error, TAG, "drive mode restore: %s (owed until the next link)",
         m_Session.lastError().c_str());
    owedRestore = {true, m_Address, original};
  }
  if (!ready) {
    logf(link, Level::Error, TAG, "10 s drive mode not confirmed");
    result.error = ShotResult::Error::DriveWriteFailed;
  } else if (!released) {
    logf(link, Level::Error, TAG, "release: %s", releaseError.c_str());
    result.error = ShotResult::Error::ReleaseFailed;
  }
  return result;
}

}  // namespace SnapBadge
