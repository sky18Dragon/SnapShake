/*
 * Control: see Control.h. Ported from furble (src/FurbleControl.cpp, MIT).
 */
#include "Control.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "CameraList.h"

namespace SnapBadge {

namespace {
constexpr const char *TAG = "Control";
using ActionType = ConnectionMachine::ActionType;

uint32_t nowMs() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}
}  // namespace

Control &Control::instance() {
  static Control control;
  return control;
}

void Control::setHooks(Hooks hooks) {
  m_Hooks = std::move(hooks);
}

Camera *Control::current() const {
  const int index = CameraList::current();
  return index == CameraRecords::kNone ? nullptr : CameraList::get(static_cast<size_t>(index));
}

void Control::boot() {
  CameraList::load();
  timed(m_Machine.boot(CameraList::current()));
}

void Control::ensureConnected() {
  timed(m_Machine.ensureConnected());
}
void Control::switchTo(int index, bool force) {
  timed(m_Machine.requestSwitch(index, force));
}
void Control::pair() {
  timed(m_Machine.requestPair());
}
void Control::retry() {
  timed(m_Machine.retry());
}
void Control::revert() {
  timed(m_Machine.revert());
}
void Control::disconnect() {
  run(m_Machine.requestDisconnect());
}

bool Control::remove(size_t index) {
  if (m_Machine.state() == ConnectionMachine::State::Connecting) {
    m_LastError = "busy connecting";
    return false;
  }
  if (static_cast<int>(index) == CameraList::current()) {
    // Tear the link down while the camera object still exists (WLAN off needs BLE).
    run(m_Machine.onListChanged(CameraRecords::kNone));
    m_Linked = nullptr;
    return CameraList::remove(index);
  }
  if (CameraList::get(index) == m_Linked) {
    m_Linked = nullptr;
  }
  const bool ok = CameraList::remove(index);
  run(m_Machine.onListChanged(CameraList::current()));
  return ok;
}

bool Control::move(size_t from, size_t to) {
  if (!CameraList::move(from, to)) {
    return false;
  }
  run(m_Machine.onListChanged(CameraList::current()));
  return true;
}

void Control::poll() {
  if (m_Machine.state() != ConnectionMachine::State::Ready || m_Linked == nullptr
      || m_Linked->isConnected()) {
    return;
  }
  ESP_LOGI(TAG, "camera dropped the link (reason 0x%X), waiting for the user (D-008)",
           static_cast<unsigned>(m_Linked->lastDisconnectReason()));
  run(m_Machine.onRemoteDisconnect());
  m_Linked->disconnect();  // release the NimBLE client
  m_Linked = nullptr;
}

void Control::timed(ConnectionMachine::Actions actions) {
  if (actions.empty()) {
    return;
  }
  const uint32_t start = nowMs();
  run(std::move(actions));
  m_LastOperationMs = nowMs() - start;
  ESP_LOGI(TAG, "operation finished in %lu ms, state %d current %d",
           static_cast<unsigned long>(m_LastOperationMs), static_cast<int>(m_Machine.state()),
           m_Machine.current());
}

void Control::run(ConnectionMachine::Actions actions) {
  for (const auto &action : actions) {
    if (m_Hooks.onStep) {
      m_Hooks.onStep(action.type, action.index);
    }
    switch (action.type) {
      case ActionType::StopWifi:
        if (m_Hooks.stopWifi) {
          m_Hooks.stopWifi();
        }
        break;
      case ActionType::DisconnectBle:
        if (m_Linked != nullptr) {
          m_Linked->disconnect();
          m_Linked = nullptr;
        }
        break;
      case ActionType::Settle:
        vTaskDelay(pdMS_TO_TICKS(kSettleMs));
        break;
      case ActionType::Connect:
        connectTo(action.index);
        return;  // connectTo() runs the follow-up actions
      case ActionType::Pair:
        pairNewCamera();
        return;
      case ActionType::SelectCurrent:
        if (!CameraList::select(static_cast<size_t>(action.index))) {
          ESP_LOGE(TAG, "could not persist current camera %d", action.index);
        }
        break;
    }
  }
}

void Control::connectTo(int index) {
  Camera *camera =
      index == CameraRecords::kNone ? nullptr : CameraList::get(static_cast<size_t>(index));
  bool ok = false;
  if (camera == nullptr) {
    const bool saved = index >= 0 && static_cast<size_t>(index) < CameraList::size();
    m_LastError = saved ? "unsupported model" : "camera not in list";  // D-102
  } else {
    ok = camera->connect(false);
    m_LastError = ok ? std::string() : camera->lastError();
  }
  if (ok) {
    m_Linked = camera;
  }
  run(m_Machine.onConnectResult(ok));
}

void Control::pairNewCamera() {
  std::unique_ptr<Camera> camera = m_Hooks.pairNew ? m_Hooks.pairNew() : nullptr;
  int index = CameraRecords::kNone;
  if (camera == nullptr) {
    m_LastError = "pairing failed";
  } else if (CameraList::find(camera->address()) == CameraRecords::kNone
             && CameraList::size() >= CameraRecords::kMaxCameras) {
    m_LastError = "camera list full";
    camera->disconnect();  // before the object goes away
  } else {
    Camera *raw = camera.get();  // owned by the list from here on
    index = CameraList::add(std::move(camera));
    if (index == CameraRecords::kNone) {
      m_LastError = "save failed";
      raw->disconnect();
    } else {
      m_Linked = raw;
    }
  }
  run(m_Machine.onPairResult(index != CameraRecords::kNone, index));
}

}  // namespace SnapBadge
