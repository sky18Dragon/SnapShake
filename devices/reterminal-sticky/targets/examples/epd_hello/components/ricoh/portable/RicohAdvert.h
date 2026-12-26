/*
 * RICOH advertising: the model code in the scan response (portable, host-tested).
 *
 * A GR camera's scan response carries manufacturer data for company 0x065F
 * (RICOH IMAGING): 5F 06 DA 01 MM ..., where MM is the model code. Located in the GR III
 * 2.21 firmware (docs/gr3_research.md section 2) and read from a real GR III 1.92 and
 * GR IV on 2026-12-13 (section 6). Used to list only the chosen model when adding a
 * camera (D-106 G3); a camera whose code cannot be read is listed for every model.
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace SnapBadge {
namespace RicohAdvert {

constexpr uint16_t kCompanyId = 0x065F;
constexpr uint8_t kNoModelCode = 0;

enum class Family : uint8_t {
  NoCode,  // no RICOH manufacturer data, or not this layout
  Gr3,     // GR III 1, GR IIIx 3, GR III HDF 5, GR IIIx HDF 6
  Gr4,     // GR IV 7, GR IV HDF 8
  Other,   // a code this firmware does not know
};

// The model code from manufacturer data as NimBLE returns it (company id first, little
// endian); kNoModelCode if the data is missing or laid out differently.
uint8_t modelCode(const uint8_t *data, size_t length);

Family family(uint8_t modelCode);

// D-106 G3: list a scanned camera for a model's driver if its code is that model's family,
// or if it has no code at all.
bool listedFor(Family driverFamily, uint8_t modelCode);

}  // namespace RicohAdvert
}  // namespace SnapBadge
