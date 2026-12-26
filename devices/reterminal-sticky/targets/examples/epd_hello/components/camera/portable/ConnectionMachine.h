/*
 * ConnectionMachine: single-camera connection state machine (portable, host-tested).
 *
 * Rules (CLAUDE.md section 4, design doc 3, tech plan section 4, D-008):
 *   - one connected camera at a time; switching = stop Wi-Fi (stream, hotspot,
 *     camera WLAN) -> disconnect BLE -> let the stack release (1.2 s) -> connect;
 *   - the current camera changes only after the new camera is connected; a failed
 *     switch can be retried or reverted to the previous camera;
 *   - the last used camera is connected at boot;
 *   - when the camera drops the link (it sleeps), do not reconnect on our own:
 *     reconnect when the user next needs the camera.
 * Inputs return the actions the driver must run, in order; the driver reports
 * Connect / Pair results back. Indices refer to the saved camera list.
 */
#pragma once

#include <cstdint>
#include <vector>

namespace SnapBadge {

class ConnectionMachine {
 public:
  enum class State : uint8_t {
    NoCamera,      // no current camera (none saved, or the current one was deleted)
    Disconnected,  // current camera known but not connected (see reason())
    Connecting,    // connecting or pairing, see target()
    Ready,         // BLE connected and secured
    SwitchFailed,  // switch / pairing failed: retry() or revert()
  };

  enum class Reason : uint8_t {
    None,
    CameraDropped,  // the camera ended the link (sleep, power off, out of range)
    ConnectFailed,
    UserRequest,
  };

  enum class ActionType : uint8_t {
    StopWifi,  // stop live view, leave the hotspot, switch the camera WLAN off
    DisconnectBle,
    Settle,         // wait for the BLE stack to release the link (tech plan: 1.2 s)
    Connect,        // index: saved camera to connect
    Pair,           // scan and pair a new camera, the driver adds it to the list
    SelectCurrent,  // index: persist as the current camera
  };

  struct Action {
    ActionType type;
    int index;
    bool operator==(const Action &other) const {
      return type == other.type && index == other.index;
    }
  };
  using Actions = std::vector<Action>;

  static constexpr int kNone = -1;

  Actions boot(int current);
  // A user action needs the camera (D-008: the only way back after the camera dropped).
  Actions ensureConnected();
  // force: run the full switch even onto the current camera (D-010 single-camera timing test).
  Actions requestSwitch(int index, bool force = false);
  Actions requestPair();
  Actions requestDisconnect();
  Actions retry();
  Actions revert();

  Actions onConnectResult(bool ok);
  // newIndex: where the driver saved the paired camera (ignored when !ok).
  Actions onPairResult(bool ok, int newIndex);
  Actions onRemoteDisconnect();
  // The saved list changed: `current` is the current camera's new index (kNone if deleted).
  Actions onListChanged(int current);

  State state() const { return m_State; }
  Reason reason() const { return m_Reason; }
  int current() const { return m_Current; }
  int target() const { return m_Target; }
  // Bumps every time a link becomes Ready (connect or pair), never repeats; 0 = no link yet.
  // Tells "the same link" apart from a new one to the same camera, or a camera re-paired
  // into a new object (D-101, review M-2).
  uint32_t linkId() const { return m_LinkId; }

 private:
  enum class Operation : uint8_t { Connect, Switch, Pair };

  Actions leaveCurrentLink(Actions tail) const;
  bool linked() const { return m_State == State::Ready || m_State == State::Connecting; }

  State m_State = State::NoCamera;
  Reason m_Reason = Reason::None;
  Operation m_Operation = Operation::Connect;
  int m_Current = kNone;
  int m_Target = kNone;
  uint32_t m_LinkId = 0;
};

}  // namespace SnapBadge
