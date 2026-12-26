#include "RicohWlanInfo.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace SnapBadge {
namespace Wlan {

namespace {

std::string trim(const std::string &s) {
  size_t begin = 0;
  size_t end = s.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(s[begin]))) {
    ++begin;
  }
  while (end > begin && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
    --end;
  }
  return s.substr(begin, end - begin);
}

std::string toUpper(std::string s) {
  for (char &c : s) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return s;
}

std::string toLower(std::string s) {
  for (char &c : s) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return s;
}

bool startsWith(const std::string &s, const char *prefix) {
  return s.rfind(prefix, 0) == 0;
}

bool isHexPair(char a, char b) {
  return std::isxdigit(static_cast<unsigned char>(a))
         && std::isxdigit(static_cast<unsigned char>(b));
}

std::string macFromRaw6(const uint8_t *data, size_t length) {
  if (length != 6) {
    return {};
  }
  char mac[18];
  std::snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", data[0], data[1], data[2],
                data[3], data[4], data[5]);
  return mac;
}

uint16_t normalizeFrequencyOrChannel(uint32_t value) {
  if (value >= 2412 && value <= 2484) {
    return static_cast<uint16_t>(value);
  }
  if (value >= 1 && value <= 14) {
    return frequencyMhzForChannel(static_cast<uint8_t>(value));
  }
  return 0;
}

uint16_t frequencyFromText(const std::string &text) {
  const char *cursor = text.c_str();
  while (*cursor != '\0') {
    while (*cursor != '\0' && !std::isdigit(static_cast<unsigned char>(*cursor))) {
      ++cursor;
    }
    if (*cursor == '\0') {
      break;
    }
    char *end = nullptr;
    const unsigned long value = std::strtoul(cursor, &end, 10);
    const uint16_t normalized = normalizeFrequencyOrChannel(value);
    if (normalized != 0) {
      return normalized;
    }
    cursor = (end != nullptr && end != cursor) ? end : cursor + 1;
  }
  return 0;
}

uint16_t frequencyFromRaw(const uint8_t *data, size_t length) {
  if (length == 0 || length > 4) {
    return 0;
  }
  uint32_t le = 0;
  uint32_t be = 0;
  for (size_t i = 0; i < length; ++i) {
    le |= static_cast<uint32_t>(data[i]) << (8 * i);
    be = (be << 8) | data[i];
  }
  const uint16_t fromLe = normalizeFrequencyOrChannel(le);
  return fromLe != 0 ? fromLe : normalizeFrequencyOrChannel(be);
}

}  // namespace

std::string printableText(const uint8_t *data, size_t length) {
  std::string text;
  for (size_t i = 0; i < length; ++i) {
    const uint8_t b = data[i];
    if (b == 0) {
      continue;
    }
    if (b == '\r' || b == '\n' || b == '\t') {
      text += ' ';
      continue;
    }
    if (b < 0x20 || b > 0x7E) {
      return {};
    }
    text += static_cast<char>(b);
  }
  return trim(text);
}

std::string quotedValue(const std::string &text, const char *key) {
  const std::string lowerText = toLower(text);
  const std::string lowerKey = toLower(key);
  const size_t keyPos = lowerText.find(lowerKey);
  if (keyPos == std::string::npos) {
    return {};
  }

  size_t sep = std::string::npos;
  for (size_t i = keyPos + lowerKey.size(); i < text.size(); ++i) {
    const char c = text[i];
    if (c == ':' || c == '=') {
      sep = i;
      break;
    }
    if (!(c == ' ' || c == '\t' || c == '"' || c == '\'')) {
      break;
    }
  }
  if (sep == std::string::npos) {
    return {};
  }

  size_t start = sep + 1;
  while (
      start < text.size()
      && (text[start] == ' ' || text[start] == '\t' || text[start] == '"' || text[start] == '\'')) {
    ++start;
  }
  size_t end = start;
  while (end < text.size()) {
    const char c = text[end];
    if (c == '"' || c == '\'' || c == ',' || c == ';' || c == '}' || c == '\r' || c == '\n') {
      break;
    }
    ++end;
  }
  return trim(text.substr(start, end - start));
}

bool looksLikeSsid(const std::string &text) {
  if (text.empty() || text.size() > 32) {
    return false;
  }
  const std::string upper = toUpper(text);
  return startsWith(upper, "GR_") || startsWith(upper, "RICOH_GR") || startsWith(upper, "GR4_")
         || startsWith(upper, "GR_4_");
}

std::string macFromText(const std::string &text) {
  for (size_t i = 0; i + 16 < text.size(); ++i) {
    const char sep = text[i + 2];
    if ((sep == ':' || sep == '-') && isHexPair(text[i], text[i + 1])
        && isHexPair(text[i + 3], text[i + 4]) && text[i + 5] == sep
        && isHexPair(text[i + 6], text[i + 7]) && text[i + 8] == sep
        && isHexPair(text[i + 9], text[i + 10]) && text[i + 11] == sep
        && isHexPair(text[i + 12], text[i + 13]) && text[i + 14] == sep
        && isHexPair(text[i + 15], text[i + 16])) {
      std::string mac = text.substr(i, 17);
      std::replace(mac.begin(), mac.end(), '-', ':');
      return toUpper(mac);
    }
  }
  return {};
}

uint16_t frequencyMhzForChannel(uint8_t channel) {
  if (channel >= 1 && channel <= 13) {
    return static_cast<uint16_t>(2407 + channel * 5);
  }
  if (channel == 14) {
    return 2484;
  }
  return 0;
}

uint8_t channelFromFrequencyMhz(uint16_t frequencyMhz) {
  if (frequencyMhz == 2484) {
    return 14;
  }
  if (frequencyMhz >= 2412 && frequencyMhz <= 2472 && ((frequencyMhz - 2407) % 5) == 0) {
    return static_cast<uint8_t>((frequencyMhz - 2407) / 5);
  }
  return 0;
}

void merge(WlanCredentials &credentials, Field field, const uint8_t *data, size_t length) {
  if (data == nullptr || length == 0) {
    return;
  }

  const std::string text = printableText(data, length);
  if (!text.empty()) {
    // Some firmware returns a key/value blob; pick fields out of it first.
    std::string value = quotedValue(text, "ssid");
    if (looksLikeSsid(value)) {
      credentials.ssid = value;
    }
    value = quotedValue(text, "passphrase");
    if (value.empty()) {
      value = quotedValue(text, "password");
    }
    if (!value.empty()) {
      credentials.passphrase = value;
      credentials.encryptedPassphrase = false;
    }
    value = quotedValue(text, "bssid");
    if (value.empty()) {
      value = macFromText(text);
    }
    if (!value.empty()) {
      credentials.bssid = value;
    }
  }

  switch (field) {
    case Field::Ssid:
      if (credentials.ssid.empty() && looksLikeSsid(text)) {
        credentials.ssid = text;
      }
      break;
    case Field::Passphrase:
      if (credentials.passphrase.empty()) {
        if (!text.empty()) {
          credentials.passphrase = text;
          credentials.encryptedPassphrase = false;
        } else {
          credentials.encryptedPassphrase = true;
        }
      }
      break;
    case Field::Bssid:
      if (credentials.bssid.empty()) {
        std::string mac = text.empty() ? std::string() : macFromText(text);
        if (mac.empty()) {
          mac = macFromRaw6(data, length);
        }
        credentials.bssid = mac;
      }
      break;
    case Field::Security:
      if (length == 1) {
        credentials.securityType = data[0];
      }
      break;
    case Field::Frequency:
    {
      uint16_t mhz = frequencyFromText(text);
      if (mhz == 0) {
        mhz = frequencyFromRaw(data, length);
      }
      const uint8_t ch = channelFromFrequencyMhz(mhz);
      if (mhz != 0 && ch != 0) {
        credentials.frequencyMhz = mhz;
        credentials.channel = ch;
      }
      break;
    }
  }

  credentials.valid = !credentials.ssid.empty() && !credentials.encryptedPassphrase
                      && (!credentials.passphrase.empty() || credentials.securityType == 0);
}

}  // namespace Wlan
}  // namespace SnapBadge
