/*
 * Gr2Setup: the phone page that adds a GR II (D-104 D2), portable logic (host-tested).
 *
 * Ported from the user's R-Core-2 (main/gr2_provisioning_logic.cpp and the form parsing of
 * main/gr2_provisioning_portal.cpp, verified on a GR II), rewritten without Arduino: form
 * decoding and checks, and the network choice list of the page (RICOH_ hotspots first).
 * The page itself, the setup hotspot and the HTTP server are the connection service's.
 */
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace SnapBadge {
namespace Gr2Setup {

constexpr const char *kHotspotPrefix = "RICOH_";
constexpr size_t kMaxSsidBytes = 32;
constexpr size_t kMinPassphraseBytes = 8;
constexpr size_t kMaxPassphraseBytes = 63;

struct ScannedNetwork {
  std::string ssid;
  int rssi = 0;
};

// Fields of the page's form.
struct Form {
  std::string ssid;        // chosen from the list
  std::string manualSsid;  // typed when the hotspot was not listed
  std::string passphrase;
};

// Percent / '+' decoding of one application/x-www-form-urlencoded value.
std::string urlDecode(const std::string &value);

// "ssid=..&manual_ssid=..&password=.." -> Form; unknown fields are ignored.
Form parseForm(const std::string &body);

// The hotspot to join: the typed SSID (trimmed) if any, else the chosen one. False if there is
// none, it is longer than 32 bytes, it is the badge's own setup hotspot, or the passphrase is
// neither empty nor 8..63 bytes.
bool validate(const Form &form, const std::string &setupSsid, std::string &ssid);

std::string escapeHtml(const std::string &value);

// <option> elements for the hotspot list: RICOH_ hotspots first (marked), then the others,
// never the setup hotspot itself. scanned: the scan ran and saw something.
std::string renderOptions(const std::vector<ScannedNetwork> &networks,
                          const std::string &setupSsid,
                          bool scanned,
                          bool english = false);

}  // namespace Gr2Setup
}  // namespace SnapBadge
