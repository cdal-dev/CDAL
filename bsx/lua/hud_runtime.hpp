// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bsx::lua::hud_runtime {

struct HudElementInfo {
    char name[128]{};
    bool found = false;
    bool has_visibility_override = false;
    bool visible = true;
};

void reset() noexcept;

// Letterbox control (MidHook at UiLetterBoxControlView::InterpolateValue_StoreRounded)
bool set_letterbox(bool enabled, float height_scale, std::string& error);
void get_letterbox(bool& out_enabled, float& out_scale) noexcept;

// Native UI control mutations (queued safely for execution on the UI thread)
bool set_hud_element(const char* name, bool visible, std::string& error);
bool clear_hud_element(const char* name, std::string& error);
bool add_class(const char* name, const char* class_name, std::string& error);
bool remove_class(const char* name, const char* class_name, std::string& error);
bool set_float_property(const char* name, uint8_t prop_id, float value, uint8_t flag, std::string& error);
bool clear_hud_overrides(std::string& error);

bool get_hud_element(const char* name, HudElementInfo& out, std::string& error);
std::vector<HudElementInfo> list_hud_elements(std::string& error);

}  // namespace bsx::lua::hud_runtime
