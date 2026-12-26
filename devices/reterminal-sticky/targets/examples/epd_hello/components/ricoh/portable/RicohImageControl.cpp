/*
 * RICOH GR image control names (see RicohImageControl.h).
 * Table ported from R-Core-2 main/image_control.cpp.
 */
#include "RicohImageControl.h"

namespace SnapBadge {
namespace RicohGr4 {

namespace {

struct Name {
  const char *effect;
  const char *name;
};

constexpr Name kNames[] = {
    {"off",                  "标准"        },
    {"col_vivid",            "鲜艳"        },
    {"efc_monochrome",       "单色"        },
    {"efc_softMonochrome",   "软单色"      },
    {"efc_hardMonochrome",   "硬单色"      },
    {"efc_highContrast",     "高对比度黑白"},
    {"efc_posiFilm",         "正片"        },
    {"efc_bleachBypass",     "留银冲洗"    },
    {"efc_retro",            "怀旧"        },
    {"efc_HDRTone",          "HDR色调"     },
    {"efc_negaFilm",         "负片"        },
    {"efc_cineYellow",       "电影(黄色)"  },
    {"efc_cineGreen",        "电影(绿色)"  },
    {"efc_crossProcess",     "正负逆冲"    },
    {"col_custom1",          "自定义1"     },
    {"col_custom2",          "自定义2"     },
    {"col_custom3",          "自定义3"     },
    {"efc_monoStandard",     "单色标准"    },
    {"efc_monoSoft",         "软单色"      },
    {"efc_monoHighContrast", "高对比度黑白"},
    {"efc_monoGrainy",       "颗粒单色"    },
    {"efc_monoSolid",        "硬单色"      },
    {"efc_monoHDRTone",      "HDR色调"     },
};

}  // namespace

std::string imageControlName(const std::string &effect) {
  for (const auto &entry : kNames) {
    if (effect == entry.effect) {
      return entry.name;
    }
  }
  return effect;
}

}  // namespace RicohGr4
}  // namespace SnapBadge
