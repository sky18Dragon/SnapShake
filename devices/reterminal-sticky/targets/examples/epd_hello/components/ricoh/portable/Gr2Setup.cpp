/*
 * Gr2Setup: see Gr2Setup.h. Ported from R-Core-2 main/gr2_provisioning_logic.cpp and
 * main/gr2_provisioning_portal.cpp (urlDecode, handleSave); the user's own project.
 */
#include "Gr2Setup.h"

#include <cctype>
#include <utility>

namespace SnapBadge {
namespace Gr2Setup {

namespace {

std::string trim(const std::string &value) {
  size_t begin = 0;
  while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) {
    ++begin;
  }
  size_t end = value.size();
  while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
    --end;
  }
  return value.substr(begin, end - begin);
}

int hexValue(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return 10 + c - 'a';
  }
  if (c >= 'A' && c <= 'F') {
    return 10 + c - 'A';
  }
  return -1;
}

bool isRicoh(const std::string &ssid) {
  return ssid.rfind(kHotspotPrefix, 0) == 0;
}

}  // namespace

std::string urlDecode(const std::string &value) {
  std::string out;
  out.reserve(value.size());
  for (size_t i = 0; i < value.size(); ++i) {
    const char c = value[i];
    if (c == '%' && i + 2 < value.size() && hexValue(value[i + 1]) >= 0
        && hexValue(value[i + 2]) >= 0) {
      out += static_cast<char>(hexValue(value[i + 1]) * 16 + hexValue(value[i + 2]));
      i += 2;
    } else if (c == '+') {
      out += ' ';
    } else {
      out += c;
    }
  }
  return out;
}

Form parseForm(const std::string &body) {
  Form form;
  size_t start = 0;
  while (start <= body.size()) {
    size_t end = body.find('&', start);
    if (end == std::string::npos) {
      end = body.size();
    }
    const std::string pair = body.substr(start, end - start);
    const size_t equals = pair.find('=');
    if (equals != std::string::npos) {
      const std::string key = pair.substr(0, equals);
      std::string value = urlDecode(pair.substr(equals + 1));
      if (key == "ssid") {
        form.ssid = std::move(value);
      } else if (key == "manual_ssid") {
        form.manualSsid = std::move(value);
      } else if (key == "password") {
        form.passphrase = std::move(value);
      }
    }
    start = end + 1;
  }
  return form;
}

bool validate(const Form &form, const std::string &setupSsid, std::string &ssid) {
  const std::string manual = trim(form.manualSsid);
  const std::string chosen = manual.empty() ? form.ssid : manual;
  const size_t length = form.passphrase.size();
  const bool passphraseOk =
      length == 0 || (length >= kMinPassphraseBytes && length <= kMaxPassphraseBytes);
  if (chosen.empty() || chosen.size() > kMaxSsidBytes || chosen == setupSsid || !passphraseOk) {
    return false;
  }
  ssid = chosen;
  return true;
}

std::string escapeHtml(const std::string &value) {
  std::string escaped;
  escaped.reserve(value.size() + 8);
  for (const char c : value) {
    switch (c) {
      case '&':
        escaped += "&amp;";
        break;
      case '<':
        escaped += "&lt;";
        break;
      case '>':
        escaped += "&gt;";
        break;
      case '"':
        escaped += "&quot;";
        break;
      case '\'':
        escaped += "&#39;";
        break;
      default:
        escaped += c;
        break;
    }
  }
  return escaped;
}

std::string renderOptions(const std::vector<ScannedNetwork> &networks,
                          const std::string &setupSsid,
                          bool scanned,
                          bool english) {
  if (!scanned) {
    if (english)
      return "<option value=''>No networks. Enable camera Wi-Fi.</option>";
    return "<option value=''>未找到网络，请确认相机 Wi-Fi 已开启</option>";
  }
  std::string html;
  bool ricohFound = false;
  size_t count = 0;
  for (int pass = 0; pass < 2; ++pass) {
    for (const ScannedNetwork &network : networks) {
      if (network.ssid.empty() || network.ssid == setupSsid) {
        continue;
      }
      const bool ricoh = isRicoh(network.ssid);
      if ((pass == 0) != ricoh) {
        continue;
      }
      ricohFound = ricohFound || ricoh;
      ++count;
      const std::string ssid = escapeHtml(network.ssid);
      html += "<option value='" + ssid + "'>";
      if (ricoh) {
        html += "★ ";
      }
      html += ssid + " (" + std::to_string(network.rssi) + " dBm)</option>";
    }
  }
  if (count == 0) {
    if (english)
      return "<option value=''>No available networks</option>";
    return "<option value=''>未找到可用网络</option>";
  }
  if (!ricohFound) {
    html = (english ? "<option value=''>No RICOH_ hotspot. Check the name before choosing.</option>"
                    : "<option value=''>未识别到 RICOH_ 热点，请确认后再选择</option>")
           + html;
  }
  return html;
}

}  // namespace Gr2Setup
}  // namespace SnapBadge
