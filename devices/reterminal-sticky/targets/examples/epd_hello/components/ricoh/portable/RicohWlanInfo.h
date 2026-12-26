/*
 * GR IV hotspot credentials read over BLE (portable, host-tested).
 *
 * Parsing rules ported from R-Core-2 (main/ricoh_ble_client.cpp:
 * printableText, maybeQuotedValue, mergeCredentialValue, frequency helpers),
 * rewritten with std::string. The passphrase is kept in RAM only and must
 * never be logged or persisted (CLAUDE.md section 4). The brand-neutral
 * WlanCredentials struct lives in lib/camera (D-102); this file was
 * portable/WlanCredentials before.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "portable/WlanCredentials.h"

namespace SnapBadge {
namespace Wlan {

// Which GR IV characteristic a raw value came from.
enum class Field : uint8_t { Ssid, Passphrase, Security, Frequency, Bssid };

// Merge one raw characteristic value into `credentials` (R-Core-2 mergeCredentialValue).
void merge(WlanCredentials &credentials, Field field, const uint8_t *data, size_t length);

// Printable ASCII view of a value; empty if it contains binary bytes.
std::string printableText(const uint8_t *data, size_t length);
// `key:value` / `key=value` lookup inside a text blob (case-insensitive key).
std::string quotedValue(const std::string &text, const char *key);
bool looksLikeSsid(const std::string &text);
std::string macFromText(const std::string &text);
uint16_t frequencyMhzForChannel(uint8_t channel);
uint8_t channelFromFrequencyMhz(uint16_t frequencyMhz);

}  // namespace Wlan
}  // namespace SnapBadge
