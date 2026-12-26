/*
 * ConnectionMachine: see ConnectionMachine.h.
 */
#include "ConnectionMachine.h"

namespace SnapBadge {

using Actions = ConnectionMachine::Actions;
using ActionType = ConnectionMachine::ActionType;

ConnectionMachine::Actions ConnectionMachine::leaveCurrentLink(Actions tail) const {
  Actions actions;
  if (linked()) {
    actions = {
        {ActionType::StopWifi,      kNone},
        {ActionType::DisconnectBle, kNone},
        {ActionType::Settle,        kNone}
    };
  }
  actions.insert(actions.end(), tail.begin(), tail.end());
  return actions;
}

Actions ConnectionMachine::boot(int current) {
  m_Current = current;
  m_Reason = Reason::None;
  if (current == kNone) {
    m_State = State::NoCamera;
    return {};
  }
  m_Operation = Operation::Connect;
  m_Target = current;
  m_State = State::Connecting;
  return {
      {ActionType::Connect, current}
  };
}

Actions ConnectionMachine::ensureConnected() {
  if (m_State != State::Disconnected) {
    return {};
  }
  m_Operation = Operation::Connect;
  m_Target = m_Current;
  m_State = State::Connecting;
  return {
      {ActionType::Connect, m_Current}
  };
}

Actions ConnectionMachine::requestSwitch(int index, bool force) {
  if (index == kNone || m_State == State::Connecting) {
    return {};  // the driver finishes the running attempt first
  }
  if (index == m_Current && m_State == State::Ready && !force) {
    return {};
  }
  Actions actions = leaveCurrentLink({
      {ActionType::Connect, index}
  });
  m_Operation = Operation::Switch;
  m_Target = index;
  m_State = State::Connecting;
  m_Reason = Reason::None;
  return actions;
}

Actions ConnectionMachine::requestPair() {
  if (m_State == State::Connecting) {
    return {};
  }
  Actions actions = leaveCurrentLink({
      {ActionType::Pair, kNone}
  });
  m_Operation = Operation::Pair;
  m_Target = kNone;
  m_State = State::Connecting;
  m_Reason = Reason::None;
  return actions;
}

Actions ConnectionMachine::requestDisconnect() {
  if (m_State != State::Ready) {
    return {};
  }
  m_State = State::Disconnected;
  m_Reason = Reason::UserRequest;
  return {
      {ActionType::StopWifi,      kNone},
      {ActionType::DisconnectBle, kNone}
  };
}

Actions ConnectionMachine::retry() {
  if (m_State != State::SwitchFailed) {
    return {};
  }
  m_State = State::Connecting;
  m_Reason = Reason::None;
  if (m_Operation == Operation::Pair) {
    return {
        {ActionType::Pair, kNone}
    };
  }
  return {
      {ActionType::Connect, m_Target}
  };
}

Actions ConnectionMachine::revert() {
  if (m_State != State::SwitchFailed) {
    return {};
  }
  m_Reason = Reason::None;
  if (m_Current == kNone) {
    m_State = State::NoCamera;
    return {};
  }
  m_Operation = Operation::Connect;
  m_Target = m_Current;
  m_State = State::Connecting;
  return {
      {ActionType::Connect, m_Current}
  };
}

Actions ConnectionMachine::onConnectResult(bool ok) {
  if (m_State != State::Connecting || m_Operation == Operation::Pair) {
    return {};  // stale result
  }
  if (ok) {
    m_State = State::Ready;
    m_Reason = Reason::None;
    ++m_LinkId;
    if (m_Operation == Operation::Switch) {
      m_Current = m_Target;
      m_Operation = Operation::Connect;
      return {
          {ActionType::SelectCurrent, m_Current}
      };
    }
    return {};
  }
  m_Reason = Reason::ConnectFailed;
  m_State = m_Operation == Operation::Switch ? State::SwitchFailed : State::Disconnected;
  return {};
}

Actions ConnectionMachine::onPairResult(bool ok, int newIndex) {
  if (m_State != State::Connecting || m_Operation != Operation::Pair) {
    return {};
  }
  if (!ok || newIndex == kNone) {
    m_Reason = Reason::ConnectFailed;
    m_State = State::SwitchFailed;
    return {};
  }
  m_Current = newIndex;
  m_Target = newIndex;
  m_Operation = Operation::Connect;
  m_State = State::Ready;
  m_Reason = Reason::None;
  ++m_LinkId;
  return {
      {ActionType::SelectCurrent, newIndex}
  };
}

Actions ConnectionMachine::onRemoteDisconnect() {
  if (m_State != State::Ready) {
    return {};  // a drop during Connecting is reported through the connect result
  }
  // D-008: no automatic reconnect; the hotspot is gone with the camera anyway.
  m_State = State::Disconnected;
  m_Reason = Reason::CameraDropped;
  return {
      {ActionType::StopWifi, kNone}
  };
}

Actions ConnectionMachine::onListChanged(int current) {
  if (current != kNone) {
    m_Current = current;
    return {};
  }
  // The current camera was deleted.
  Actions actions;
  if (linked() && m_Operation != Operation::Pair) {
    actions = {
        {ActionType::StopWifi,      kNone},
        {ActionType::DisconnectBle, kNone}
    };
  }
  m_Current = kNone;
  m_Target = kNone;
  m_Reason = Reason::UserRequest;
  m_State = State::NoCamera;
  return actions;
}

}  // namespace SnapBadge
