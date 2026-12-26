/*
 * Control: the single connection target and the connection state machine driver.
 *
 * Ported from furble (src/FurbleControl.{h,cpp}, MIT): furble keeps a list of
 * targets, each with its own task; SnapBadge keeps exactly one target (CLAUDE.md
 * section 4) and runs everything on the camera control task owned by the
 * connection service (tech plan section 3), so there is no per-target task.
 * The state decisions live in ConnectionMachine (host-tested); Control executes
 * its actions. Work that belongs to upper layers is injected as hooks:
 *   stopWifi  stop live view, leave the hotspot, switch the camera WLAN off;
 *   pairNew   scan for a camera of a supported brand and pair it (D-011).
 * Call every method from the camera control task only.
 */
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "Camera.h"
#include "portable/ConnectionMachine.h"

namespace SnapBadge {

class Control {
 public:
  struct Hooks {
    std::function<void()> stopWifi;
    std::function<std::unique_ptr<Camera>()> pairNew;
    // Called before each step runs, so the UI can show the real stage (design doc 3).
    std::function<void(ConnectionMachine::ActionType type, int index)> onStep;
  };

  // Tech plan section 4: let the stack release the old link before the next connect.
  static constexpr uint32_t kSettleMs = 1200;

  static Control &instance();

  void setHooks(Hooks hooks);

  // Load the saved list and connect the last used camera.
  void boot();
  void ensureConnected();
  void switchTo(int index, bool force = false);
  void pair();
  void retry();
  void revert();
  void disconnect();
  bool remove(size_t index);
  bool move(size_t from, size_t to);
  // Notice the camera dropping the link (call periodically).
  void poll();

  // The current camera object (may be disconnected), nullptr if none.
  Camera *current() const;
  // The camera with the live link, nullptr if none.
  Camera *linked() const { return m_Linked; }
  const ConnectionMachine &machine() const { return m_Machine; }
  // Id of the link linked() belongs to (ConnectionMachine::linkId, D-101); compare it instead
  // of the camera pointer, which a re-paired camera can reuse.
  uint32_t linkId() const { return m_Machine.linkId(); }
  // Duration of the last connect / switch / pair, from request to result.
  uint32_t lastOperationMs() const { return m_LastOperationMs; }
  const std::string &lastError() const { return m_LastError; }

 private:
  Control() = default;

  void run(ConnectionMachine::Actions actions);
  void timed(ConnectionMachine::Actions actions);
  void connectTo(int index);
  void pairNewCamera();

  Hooks m_Hooks;
  ConnectionMachine m_Machine;
  Camera *m_Linked = nullptr;
  uint32_t m_LastOperationMs = 0;
  std::string m_LastError;
};

}  // namespace SnapBadge
