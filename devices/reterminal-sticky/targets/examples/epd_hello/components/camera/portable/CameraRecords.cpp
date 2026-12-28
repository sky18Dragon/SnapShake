/*
 * CameraRecords: see CameraRecords.h.
 */
#include "CameraRecords.h"

namespace SnapBadge {

namespace {

// Blob layout (little endian):
//   u8 version, u8 count, i8 current,
//   v1: count x { u32 type, u8 addressType, u8 address[6], u8 nameLength, name bytes }
//   v2: count x { u32 type, u8 kind, u8 addressType, u8 address[6], u8 nameLength, name bytes }
constexpr uint8_t kBlobVersionBle = 1;
constexpr uint8_t kBlobVersionKind = 2;
constexpr size_t kAddressBytes = 6;
constexpr size_t kHeaderBytes = 3;

void putU32(std::vector<uint8_t> &out, uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<uint8_t>(value >> (8 * i)));
  }
}

// At most maxBytes, cut at a UTF-8 character boundary (continuation bytes are 10xxxxxx).
std::string clampTo(const std::string &name, size_t maxBytes) {
  if (name.size() <= maxBytes) {
    return name;
  }
  size_t length = maxBytes;
  while (length > 0 && (static_cast<uint8_t>(name[length]) & 0xC0) == 0x80) {
    --length;
  }
  return name.substr(0, length);
}

}  // namespace

std::string CameraRecords::clampName(const std::string &name) {
  return clampTo(name, kMaxNameLength);
}

bool CameraRecords::nameTaken(const std::string &name, uint64_t address) const {
  for (const auto &record : m_Records) {
    if (record.address != address && record.name == name) {
      return true;
    }
  }
  return false;
}

std::string CameraRecords::uniqueName(const std::string &name, uint64_t address) const {
  const std::string base = clampName(name);
  if (!nameTaken(base, address)) {
    return base;
  }
  // At most kMaxCameras - 1 other entries: a free number is always found by then.
  for (size_t number = 2; number <= kMaxCameras; ++number) {
    const std::string suffix = " " + std::to_string(number);
    const std::string candidate = clampTo(base, kMaxNameLength - suffix.size()) + suffix;
    if (!nameTaken(candidate, address)) {
      return candidate;
    }
  }
  return base;
}

int CameraRecords::find(uint64_t address) const {
  for (size_t i = 0; i < m_Records.size(); ++i) {
    if (m_Records[i].address == address) {
      return static_cast<int>(i);
    }
  }
  return kNone;
}

CameraRecords::AddResult CameraRecords::add(const CameraRecord &record, int *index) {
  CameraRecord clamped = record;
  clamped.name = uniqueName(record.name, record.address);
  // Same kind and address: a BLE address equal to a BSSID is a different camera.
  int existing = kNone;
  for (size_t i = 0; i < m_Records.size() && existing == kNone; ++i) {
    if (m_Records[i].address == record.address && m_Records[i].kind == record.kind) {
      existing = static_cast<int>(i);
    }
  }
  if (existing != kNone) {
    m_Records[existing] = clamped;
    if (index != nullptr) {
      *index = existing;
    }
    return AddResult::Updated;
  }
  if (m_Records.size() >= kMaxCameras) {
    return AddResult::Full;
  }
  m_Records.push_back(clamped);
  if (index != nullptr) {
    *index = static_cast<int>(m_Records.size() - 1);
  }
  return AddResult::Added;
}

bool CameraRecords::remove(size_t index) {
  if (index >= m_Records.size()) {
    return false;
  }
  m_Records.erase(m_Records.begin() + static_cast<long>(index));
  const int removed = static_cast<int>(index);
  if (m_Current == removed) {
    m_Current = kNone;
  } else if (m_Current > removed) {
    --m_Current;
  }
  return true;
}

bool CameraRecords::rename(size_t index, const std::string &name) {
  if (index >= m_Records.size() || name.empty()) {
    return false;
  }
  m_Records[index].name = clampName(name);
  return true;
}

bool CameraRecords::move(size_t from, size_t to) {
  if (from >= m_Records.size() || to >= m_Records.size()) {
    return false;
  }
  if (from == to) {
    return true;
  }
  const uint64_t currentAddress = m_Current != kNone ? m_Records[m_Current].address : 0;
  const CameraRecord moved = m_Records[from];
  m_Records.erase(m_Records.begin() + static_cast<long>(from));
  m_Records.insert(m_Records.begin() + static_cast<long>(to), moved);
  if (m_Current != kNone) {
    m_Current = find(currentAddress);
  }
  return true;
}

bool CameraRecords::select(size_t index) {
  if (index >= m_Records.size()) {
    return false;
  }
  m_Current = static_cast<int>(index);
  return true;
}

void CameraRecords::clear() {
  m_Records.clear();
  m_Current = kNone;
}

std::vector<uint8_t> CameraRecords::encode() const {
  bool bleOnly = true;
  for (const auto &record : m_Records) {
    bleOnly = bleOnly && record.kind == IdentityKind::BleAddress;
  }
  std::vector<uint8_t> out;
  out.push_back(bleOnly ? kBlobVersionBle : kBlobVersionKind);
  out.push_back(static_cast<uint8_t>(m_Records.size()));
  out.push_back(static_cast<uint8_t>(static_cast<int8_t>(m_Current)));
  for (const auto &record : m_Records) {
    putU32(out, record.type);
    if (!bleOnly) {
      out.push_back(static_cast<uint8_t>(record.kind));
    }
    out.push_back(record.addressType);
    for (size_t i = 0; i < kAddressBytes; ++i) {
      out.push_back(static_cast<uint8_t>(record.address >> (8 * i)));
    }
    out.push_back(static_cast<uint8_t>(record.name.size()));
    out.insert(out.end(), record.name.begin(), record.name.end());
  }
  return out;
}

bool CameraRecords::decode(const uint8_t *data, size_t length) {
  if (data == nullptr || length < kHeaderBytes
      || (data[0] != kBlobVersionBle && data[0] != kBlobVersionKind)) {
    return false;
  }
  const bool hasKind = data[0] == kBlobVersionKind;
  const size_t count = data[1];
  const int current = static_cast<int8_t>(data[2]);
  if (count > kMaxCameras || current < kNone || current >= static_cast<int>(count)) {
    return false;
  }

  std::vector<CameraRecord> records;
  size_t pos = kHeaderBytes;
  for (size_t n = 0; n < count; ++n) {
    if (length - pos < 4 + (hasKind ? 1u : 0u) + 1 + kAddressBytes + 1) {
      return false;
    }
    CameraRecord record;
    for (int i = 0; i < 4; ++i) {
      record.type |= static_cast<uint32_t>(data[pos++]) << (8 * i);
    }
    if (hasKind) {
      const uint8_t kind = data[pos++];
      if (kind > static_cast<uint8_t>(IdentityKind::WifiBssid)) {
        return false;
      }
      record.kind = static_cast<IdentityKind>(kind);
    }
    record.addressType = data[pos++];
    for (size_t i = 0; i < kAddressBytes; ++i) {
      record.address |= static_cast<uint64_t>(data[pos++]) << (8 * i);
    }
    const size_t nameLength = data[pos++];
    if (nameLength > kMaxNameLength || length - pos < nameLength) {
      return false;
    }
    record.name.assign(reinterpret_cast<const char *>(data + pos), nameLength);
    pos += nameLength;
    records.push_back(record);
  }
  if (pos != length) {
    return false;
  }

  m_Records = records;
  m_Current = current;
  return true;
}

}  // namespace SnapBadge
