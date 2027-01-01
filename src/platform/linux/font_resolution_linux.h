#pragma once

#include <dlfcn.h>
#include <gtk/gtk.h>
#include <pango/pangocairo.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

#include "../../font_manager.h"

namespace nativeapi {
namespace linux_font {

inline std::string ToLowerAscii(const std::string& input) {
  std::string out;
  out.reserve(input.size());
  for (unsigned char ch : input) {
    out.push_back(static_cast<char>(std::tolower(ch)));
  }
  return out;
}

/// Maps cross-platform system UI font aliases (such as "Segoe UI" or "SF Pro")
/// to empty string so Pango measurement, GTK CSS, and FontManager all inherit
/// the exact same default GTK theme font, and normalizes generic family aliases.
inline std::string NormalizeLinuxFontFamily(const std::string& family) {
  if (family.empty() || ToLowerAscii(family) == "system-ui" || family == "-apple-system" ||
      family == "BlinkMacSystemFont" || family == "Segoe UI" || family == "SF Pro" ||
      family == "SF Pro Text" || family == "SF Pro Display" || family == ".AppleSystemUIFont") {
    return "";
  }
  if (family == "monospace" || family == "ui-monospace" || family == "Consolas" ||
      family == "SF Mono" || family == "Menlo" || family == "Courier New") {
    return "monospace";
  }
  if (family == "serif" || family == "ui-serif" || family == "Georgia" ||
      family == "New York" || family == "Times New Roman") {
    return "serif";
  }
  if (family == "sans-serif" || family == "ui-sans-serif") {
    return "sans-serif";
  }
  return family;
}

inline bool IsLinuxGenericFamily(const std::string& family) {
  const std::string norm = NormalizeLinuxFontFamily(family);
  return norm.empty() || norm == "sans-serif" || norm == "sans" || norm == "monospace" ||
         norm == "serif";
}

inline const char* ActiveLinuxBackendName() {
#if defined(NATIVEAPI_LINUX_GTK4) || (GTK_MAJOR_VERSION >= 4)
  return "Pango/GTK4";
#else
  return "Pango/GTK3";
#endif
}

inline bool IsGtkSettingsSafeToRead() {
#if defined(NATIVEAPI_LINUX_GTK4) || (GTK_MAJOR_VERSION >= 4)
  return gtk_is_initialized() != FALSE;
#else
  return gdk_display_get_default() != nullptr;
#endif
}

inline PangoFontDescription* CreateBaseFontDescription() {
  PangoFontDescription* desc = nullptr;
  if (IsGtkSettingsSafeToRead()) {
    if (GtkSettings* settings = gtk_settings_get_default()) {
      gchar* font_name = nullptr;
      g_object_get(settings, "gtk-font-name", &font_name, nullptr);
      if (font_name && *font_name) {
        desc = pango_font_description_from_string(font_name);
      }
      g_free(font_name);
    }
  }
  if (!desc) {
    desc = pango_font_description_new();
    pango_font_description_set_family(desc, "Sans");
    pango_font_description_set_absolute_size(desc, 13 * PANGO_SCALE);
  }
  return desc;
}

inline PangoFontFamily* FindPangoFamily(PangoFontMap* font_map, const std::string& family_name) {
  if (!font_map || family_name.empty()) return nullptr;
  PangoFontFamily** families = nullptr;
  int n_families = 0;
  pango_font_map_list_families(font_map, &families, &n_families);
  const std::string target_lower = ToLowerAscii(family_name);
  PangoFontFamily* found = nullptr;
  for (int i = 0; i < n_families; ++i) {
    const char* name = families[i] ? pango_font_family_get_name(families[i]) : nullptr;
    if (name && ToLowerAscii(name) == target_lower) {
      found = families[i];
      break;
    }
  }
  g_free(families);
  return found;
}

inline bool FontMapHasFamily(PangoFontMap* font_map, const std::string& family_name) {
  return FindPangoFamily(font_map, family_name) != nullptr;
}

// Optional runtime HarfBuzz OT inspection via dlsym(RTLD_DEFAULT, ...) so
// builds never require an explicit -lharfbuzz link flag while still reading
// exact variable `wght` axis bounds and PostScript names whenever Pango loads
// HarfBuzz in-process.
namespace hb_dyn {

struct AxisInfo {
  unsigned int axis_index;
  uint32_t tag;
  unsigned int name_id;
  unsigned int flags;
  float min_value;
  float default_value;
  float max_value;
  unsigned int reserved;
};

using PangoFontGetHbFontFn = void* (*)(PangoFont*);
using HbFontGetFaceFn = void* (*)(void*);
using HbOtVarFindAxisInfoFn = int (*)(void*, uint32_t, AxisInfo*);
using HbOtNameGetUtf8Fn = unsigned int (*)(void*, unsigned int, void*, unsigned int*, char*);

struct Symbols {
  PangoFontGetHbFontFn pango_get_hb_font = nullptr;
  HbFontGetFaceFn hb_font_get_face = nullptr;
  HbOtVarFindAxisInfoFn hb_ot_var_find_axis_info = nullptr;
  HbOtNameGetUtf8Fn hb_ot_name_get_utf8 = nullptr;

  Symbols() {
    pango_get_hb_font =
        reinterpret_cast<PangoFontGetHbFontFn>(dlsym(RTLD_DEFAULT, "pango_font_get_hb_font"));
    hb_font_get_face =
        reinterpret_cast<HbFontGetFaceFn>(dlsym(RTLD_DEFAULT, "hb_font_get_face"));
    hb_ot_var_find_axis_info = reinterpret_cast<HbOtVarFindAxisInfoFn>(
        dlsym(RTLD_DEFAULT, "hb_ot_var_find_axis_info"));
    hb_ot_name_get_utf8 =
        reinterpret_cast<HbOtNameGetUtf8Fn>(dlsym(RTLD_DEFAULT, "hb_ot_name_get_utf8"));
  }
};

inline const Symbols& GetSymbols() {
  static const Symbols symbols;
  return symbols;
}

inline bool ReadVariableWeightRange(PangoFont* font, int* out_min, int* out_max, int* active = nullptr) {
  if (out_min) *out_min = 0;
  if (out_max) *out_max = 0;
  if (!font) return false;
  const auto& sym = GetSymbols();
  if (!sym.pango_get_hb_font || !sym.hb_font_get_face || !sym.hb_ot_var_find_axis_info) {
    return false;
  }
  void* hb_font = sym.pango_get_hb_font(font);
  void* hb_face = hb_font ? sym.hb_font_get_face(hb_font) : nullptr;
  if (!hb_face) return false;
  constexpr uint32_t kWghtTag =
      (static_cast<uint32_t>('w') << 24) | (static_cast<uint32_t>('g') << 16) |
      (static_cast<uint32_t>('h') << 8) | static_cast<uint32_t>('t');
  AxisInfo axis{};
  if (sym.hb_ot_var_find_axis_info(hb_face, kWghtTag, &axis) &&
      axis.max_value > axis.min_value) {
    if (out_min) *out_min = std::clamp(static_cast<int>(std::lround(axis.min_value)), 1, 1000);
    if (out_max) *out_max = std::clamp(static_cast<int>(std::lround(axis.max_value)), 1, 1000);
    if (active) {
      // Pango's description can report a rounded Fontconfig weight for a
      // variable instance. Prefer the actual HarfBuzz design coordinate.
      using DesignCoordinates = const float* (*)(void*, unsigned int*);
      static auto get_coords = reinterpret_cast<DesignCoordinates>(
          dlsym(RTLD_DEFAULT, "hb_font_get_var_coords_design"));
      unsigned int length = 0;
      const float* coords = get_coords ? get_coords(hb_font, &length) : nullptr;
      if (coords && axis.axis_index < length && std::isfinite(coords[axis.axis_index])) {
        const float value = std::clamp(coords[axis.axis_index], axis.min_value, axis.max_value);
        *active = static_cast<int>(std::lround(value));
      }
    }
    return true;
  }
  return false;
}

inline std::string ReadPostScriptName(PangoFont* font) {
  if (!font) return {};
  const auto& sym = GetSymbols();
  if (!sym.pango_get_hb_font || !sym.hb_font_get_face || !sym.hb_ot_name_get_utf8) {
    return {};
  }
  void* hb_font = sym.pango_get_hb_font(font);
  void* hb_face = hb_font ? sym.hb_font_get_face(hb_font) : nullptr;
  if (!hb_face) return {};
  constexpr unsigned int kNameIdPostScript = 6;
  constexpr unsigned int kNameIdFullName = 4;
  auto read_name = [&](unsigned int name_id) -> std::string {
    char buf[256] = {};
    unsigned int size = static_cast<unsigned int>(sizeof(buf));
    const unsigned int total = sym.hb_ot_name_get_utf8(hb_face, name_id, nullptr, &size, buf);
    if (total > 0 && size > 0 && buf[0] != '\0') {
      return std::string(buf);
    }
    return {};
  };
  std::string ps = read_name(kNameIdPostScript);
  return !ps.empty() ? ps : read_name(kNameIdFullName);
}

}  // namespace hb_dyn

inline bool ParseWghtVariation(const char* variations, int* out_weight) {
  if (!variations || !*variations || !out_weight) return false;
  const std::string s(variations);
  const size_t pos = s.find("wght=");
  if (pos == std::string::npos) return false;
  const char* num_start = s.c_str() + pos + 5;
  char* num_end = nullptr;
  const double val = std::strtod(num_start, &num_end);
  if (num_end == num_start || !std::isfinite(val) || val <= 0.0) return false;
  *out_weight = std::clamp(static_cast<int>(std::lround(val)), 1, 1000);
  return true;
}

inline FontMatchResult ResolveLinuxFontMatch(const FontMatchOptions& options) {
  FontMatchResult result;
  result.backend = ActiveLinuxBackendName();
  result.requested_family = options.font_family;
  result.requested_weight = options.font_weight;
  result.requested_italic = options.italic;
  result.fallback_granularity = FontFallbackGranularity::GlyphRun;

  // Fresh font map picks up installed/removed fonts immediately after Refresh().
  PangoFontMap* font_map = pango_cairo_font_map_new();
  bool owns_map = true;
  if (!font_map) {
    font_map = pango_cairo_font_map_get_default();
    owns_map = false;
  }
  if (!font_map) {
    result.status = FontMatchStatus::Unavailable;
    result.is_available = false;
    result.fallback_granularity = FontFallbackGranularity::Unavailable;
    return result;
  }

  PangoContext* context = pango_font_map_create_context(font_map);
  if (!context) {
    if (owns_map) g_object_unref(font_map);
    result.status = FontMatchStatus::Unavailable;
    result.is_available = false;
    result.fallback_granularity = FontFallbackGranularity::Unavailable;
    return result;
  }

  PangoFontDescription* desc = CreateBaseFontDescription();
  const bool is_generic = IsLinuxGenericFamily(options.font_family);
  const std::string normalized_family = NormalizeLinuxFontFamily(options.font_family);
  bool is_family_fallback = false;
  if (!is_generic && !normalized_family.empty()) {
    is_family_fallback = !FontMapHasFamily(font_map, normalized_family);
  }
  if (!is_family_fallback && !normalized_family.empty()) {
    pango_font_description_set_family(desc, normalized_family.c_str());
  }

  const int requested_weight =
      options.font_weight <= 0 ? 400 : std::clamp(options.font_weight, 100, 900);
  if (options.font_size > 0.0) {
    pango_font_description_set_absolute_size(
        desc, static_cast<gint>(std::lround(options.font_size * PANGO_SCALE)));
  }
  pango_font_description_set_weight(desc, static_cast<PangoWeight>(requested_weight));
  pango_font_description_set_style(
      desc, options.italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);

  PangoFont* font = pango_font_map_load_font(font_map, context, desc);
  if (!font) {
    pango_font_description_free(desc);
    g_object_unref(context);
    if (owns_map) g_object_unref(font_map);
    result.status = FontMatchStatus::Unavailable;
    result.is_available = false;
    return result;
  }

  int var_min = 0;
  int var_max = 0;
  bool is_variable = hb_dyn::ReadVariableWeightRange(font, &var_min, &var_max);
#if PANGO_VERSION_CHECK(1, 42, 0)
  if (is_variable) {
    const std::string variations =
        "wght=" + std::to_string(std::clamp(requested_weight, var_min, var_max));
    pango_font_description_set_variations(desc, variations.c_str());
    if (auto* instance = pango_font_map_load_font(font_map, context, desc)) {
      g_object_unref(font);
      font = instance;
    }
  }
#endif
  PangoFontDescription* resolved_desc = pango_font_describe(font);
  std::string resolved_family;
  int resolved_weight = 400;
  bool resolved_italic = false;
  if (resolved_desc) {
    if (const char* fam = pango_font_description_get_family(resolved_desc)) {
      resolved_family = fam;
    }
    resolved_weight = static_cast<int>(pango_font_description_get_weight(resolved_desc));
    const PangoStyle st = pango_font_description_get_style(resolved_desc);
    resolved_italic = (st == PANGO_STYLE_ITALIC || st == PANGO_STYLE_OBLIQUE);
#if PANGO_VERSION_CHECK(1, 42, 0)
    int var_w = 0;
    if (ParseWghtVariation(pango_font_description_get_variations(resolved_desc), &var_w)) {
      resolved_weight = var_w;
    }
#endif
    pango_font_description_free(resolved_desc);
  }

  if (is_variable) {
    hb_dyn::ReadVariableWeightRange(font, nullptr, nullptr, &resolved_weight);
  }
  PangoFontFamily* matched_family = FindPangoFamily(font_map, resolved_family);
#if PANGO_VERSION_CHECK(1, 44, 0)
  if (!is_variable && matched_family && pango_font_family_is_variable(matched_family)) {
    is_variable = true;
  }
#endif

  std::string resolved_face;
  bool face_synthesized = false;
#if PANGO_VERSION_CHECK(1, 46, 0)
  // A variable instance between named weights need not have an Fc face.
  // pango_font_get_face can assert instead of returning null for that case.
  // Use the axis weight and the family enumeration below for variable fonts.
  if (!is_variable) {
    if (PangoFontFace* face = pango_font_get_face(font)) {
      if (const char* fn = pango_font_face_get_face_name(face)) {
        resolved_face = fn;
      }
      face_synthesized = pango_font_face_is_synthesized(face) != FALSE;
    }
  }
#endif

  // Cross-check family faces to determine face name (if Pango < 1.46) and
  // distinguish synthetic bold vs synthetic oblique.
  bool has_native_italic_face = false;
  bool has_native_matching_weight = false;
  if (matched_family) {
    PangoFontFace** faces = nullptr;
    int n_faces = 0;
    pango_font_family_list_faces(matched_family, &faces, &n_faces);
    for (int i = 0; i < n_faces; ++i) {
      if (!faces[i]) continue;
      const bool synth = pango_font_face_is_synthesized(faces[i]) != FALSE;
      PangoFontDescription* fdesc = pango_font_face_describe(faces[i]);
      if (!fdesc) continue;
      const int fw = static_cast<int>(pango_font_description_get_weight(fdesc));
      const PangoStyle fst = pango_font_description_get_style(fdesc);
      const bool f_it = (fst == PANGO_STYLE_ITALIC || fst == PANGO_STYLE_OBLIQUE);
      if (!synth) {
        if (f_it) has_native_italic_face = true;
        if (std::abs(fw - resolved_weight) <= 25) has_native_matching_weight = true;
      }
      if (resolved_face.empty() && std::abs(fw - resolved_weight) <= 25 && f_it == resolved_italic) {
        if (const char* fn = pango_font_face_get_face_name(faces[i])) {
          resolved_face = fn;
        }
      }
      pango_font_description_free(fdesc);
    }
    g_free(faces);
  }

  const double effective_size =
      options.font_size > 0.0
          ? options.font_size
          : std::max(0.0, static_cast<double>(pango_font_description_get_size(desc)) /
                              static_cast<double>(PANGO_SCALE));

  result.status = FontMatchStatus::Resolved;
  result.is_available = true;
  result.resolved_family = resolved_family;
  result.resolved_face = resolved_face.empty() ? resolved_family : resolved_face;
  result.postscript_name = hb_dyn::ReadPostScriptName(font);
  result.font_size = effective_size;
  result.resolved_weight = resolved_weight;
  result.resolved_italic = resolved_italic;
  result.is_variable_font = is_variable;
  result.is_synthetic_bold =
      !is_variable && face_synthesized && requested_weight >= 600 && !has_native_matching_weight;
  result.is_synthetic_italic =
      options.italic && ((face_synthesized && !has_native_italic_face) ||
                         (resolved_italic && !has_native_italic_face));
  result.is_family_fallback = is_family_fallback;
  result.is_weight_approximated =
      (std::abs(resolved_weight - requested_weight) > 25) || result.is_synthetic_bold;

  // Inspect per-glyph / run fallback using PangoLayout on the exact same
  // PangoContext + PangoFontDescription used for rendering & measurement.
  if (!options.sample_text.empty()) {
    if (PangoLayout* layout = pango_layout_new(context)) {
      pango_layout_set_font_description(layout, desc);
      pango_layout_set_text(layout, options.sample_text.c_str(),
                            static_cast<int>(options.sample_text.size()));
      const std::string primary_lower = ToLowerAscii(resolved_family);
      std::unordered_set<std::string> seen;
      if (PangoLayoutIter* iter = pango_layout_get_iter(layout)) {
        do {
          PangoGlyphItem* run = pango_layout_iter_get_run_readonly(iter);
          if (!run || !run->item || !run->item->analysis.font) continue;
          PangoFontDescription* rdesc = pango_font_describe(run->item->analysis.font);
          if (!rdesc) continue;
          if (const char* rfam = pango_font_description_get_family(rdesc)) {
            const std::string run_family(rfam);
            const std::string run_lower = ToLowerAscii(run_family);
            if (!run_family.empty() && run_lower != primary_lower &&
                seen.insert(run_lower).second) {
              result.glyph_fallback_families.push_back(run_family);
            }
          }
          pango_font_description_free(rdesc);
        } while (pango_layout_iter_next_run(iter));
        pango_layout_iter_free(iter);
      }
      g_object_unref(layout);
    }
    result.is_glyph_fallback = !result.glyph_fallback_families.empty();
  }

  result.is_fallback = result.is_family_fallback || result.is_weight_approximated ||
                       result.is_glyph_fallback || result.is_synthetic_bold ||
                       result.is_synthetic_italic;

  g_object_unref(font);
  pango_font_description_free(desc);
  g_object_unref(context);
  if (owns_map) g_object_unref(font_map);
  return result;
}

inline bool QueryLinuxFamilyCapabilities(const std::string& family_name,
                                         FontFamilyCapabilities& out_caps,
                                         std::vector<FontFaceInfo>& out_faces) {
  out_caps = FontFamilyCapabilities{};
  out_caps.backend = ActiveLinuxBackendName();
  out_caps.requested_family = family_name;
  out_caps.fallback_granularity = FontFallbackGranularity::GlyphRun;
  out_faces.clear();

  PangoFontMap* font_map = pango_cairo_font_map_new();
  bool owns_map = true;
  if (!font_map) {
    font_map = pango_cairo_font_map_get_default();
    owns_map = false;
  }
  if (!font_map) {
    out_caps.fallback_granularity = FontFallbackGranularity::Unavailable;
    return false;
  }

  PangoContext* context = pango_font_map_create_context(font_map);
  if (!context) {
    if (owns_map) g_object_unref(font_map);
    out_caps.fallback_granularity = FontFallbackGranularity::Unavailable;
    return false;
  }

  const bool is_generic = IsLinuxGenericFamily(family_name);
  std::string target_family = NormalizeLinuxFontFamily(family_name);
  PangoFontFamily* pango_family = nullptr;

  if (is_generic) {
    // Resolve the generic alias via Pango to find its concrete family.
    PangoFontDescription* desc = CreateBaseFontDescription();
    if (!target_family.empty()) {
      pango_font_description_set_family(desc, target_family.c_str());
    }
    if (PangoFont* loaded = pango_font_map_load_font(font_map, context, desc)) {
      if (PangoFontDescription* rdesc = pango_font_describe(loaded)) {
        if (const char* rfam = pango_font_description_get_family(rdesc)) {
          pango_family = FindPangoFamily(font_map, rfam);
        }
        pango_font_description_free(rdesc);
      }
      g_object_unref(loaded);
    }
    pango_font_description_free(desc);
  } else {
    pango_family = FindPangoFamily(font_map, target_family);
  }

  if (!pango_family) {
    g_object_unref(context);
    if (owns_map) g_object_unref(font_map);
    return false;
  }

  const char* canonical_cstr = pango_font_family_get_name(pango_family);
  const std::string canonical_family = canonical_cstr ? canonical_cstr : "";
  bool family_is_variable = false;
#if PANGO_VERSION_CHECK(1, 44, 0)
  family_is_variable = pango_font_family_is_variable(pango_family) != FALSE;
#endif

  PangoFontFace** raw_faces = nullptr;
  int n_faces = 0;
  pango_font_family_list_faces(pango_family, &raw_faces, &n_faces);

  std::vector<FontFaceInfo> faces;
  std::unordered_set<std::string> dedup;
  int min_w = 1000;
  int max_w = 0;
  bool any_variable = family_is_variable;
  bool supports_italic = false;

  for (int i = 0; i < n_faces; ++i) {
    PangoFontFace* face = raw_faces[i];
    if (!face || pango_font_face_is_synthesized(face)) {
      continue;
    }
    PangoFontDescription* fdesc = pango_font_face_describe(face);
    if (!fdesc) continue;
    const int weight = static_cast<int>(pango_font_description_get_weight(fdesc));
    const PangoStyle st = pango_font_description_get_style(fdesc);
    const bool is_italic = (st == PANGO_STYLE_ITALIC || st == PANGO_STYLE_OBLIQUE);
    const char* fn = pango_font_face_get_face_name(face);
    const std::string face_name = fn ? fn : "";

    std::string ps_name;
    int axis_min = weight;
    int axis_max = weight;
    bool face_var = family_is_variable;

    pango_font_description_set_absolute_size(fdesc, 13 * PANGO_SCALE);
    if (PangoFont* loaded = pango_font_map_load_font(font_map, context, fdesc)) {
      ps_name = hb_dyn::ReadPostScriptName(loaded);
      int hb_min = 0;
      int hb_max = 0;
      if (hb_dyn::ReadVariableWeightRange(loaded, &hb_min, &hb_max)) {
        face_var = true;
        axis_min = hb_min;
        axis_max = hb_max;
      }
      g_object_unref(loaded);
    }
    pango_font_description_free(fdesc);

    const std::string key =
        std::to_string(weight) + "|" + (is_italic ? "1" : "0") + "|" + face_name;
    if (!dedup.insert(key).second) continue;

    FontFaceInfo info;
    info.is_available = true;
    info.family_name = canonical_family;
    info.face_name = face_name.empty() ? canonical_family : face_name;
    info.postscript_name = ps_name;
    info.weight = weight;
    info.italic = is_italic;
    info.is_variable = face_var;
    info.min_weight = face_var ? axis_min : weight;
    info.max_weight = face_var ? axis_max : weight;

    if (face_var) {
      any_variable = true;
      min_w = std::min(min_w, axis_min);
      max_w = std::max(max_w, axis_max);
    } else if (weight > 0) {
      min_w = std::min(min_w, weight);
      max_w = std::max(max_w, weight);
    }
    if (is_italic) {
      supports_italic = true;
    }
    faces.push_back(std::move(info));
  }
  g_free(raw_faces);
  g_object_unref(context);
  if (owns_map) g_object_unref(font_map);

  if (faces.empty()) {
    return false;
  }

  std::sort(faces.begin(), faces.end(), [](const FontFaceInfo& a, const FontFaceInfo& b) {
    if (a.weight != b.weight) return a.weight < b.weight;
    if (a.italic != b.italic) return !a.italic && b.italic;
    return a.face_name < b.face_name;
  });

  out_caps.is_available = true;
  out_caps.resolved_family = canonical_family;
  out_caps.is_variable_weight = any_variable;
  out_caps.weight_matching_mode = any_variable ? FontWeightMatchingMode::VariableAxis
                                               : FontWeightMatchingMode::DiscreteFaces;
  out_caps.min_weight = min_w <= max_w ? min_w : 0;
  out_caps.max_weight = min_w <= max_w ? max_w : 0;
  out_caps.supports_italic = supports_italic;
  out_faces = std::move(faces);
  return true;
}

}  // namespace linux_font
}  // namespace nativeapi
