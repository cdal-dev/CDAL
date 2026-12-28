// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "bidi_arabic.hpp"
#include "imgui.h"
#include <algorithm>
#include <cfloat>
#include <string>
#include <string_view>

namespace bsx::overlay {

inline bool wrap_for_font(std::string_view text, float width, ImFont* font, float px, std::string& out) {
    return wrap_arabic(text, width, [&](const char* s) { return font->CalcTextSizeA(px, FLT_MAX, 0.0f, s).x; }, out);
}

// Wrapped text at the cursor. Without a width it uses the room that is left on the line.
inline void draw_wrapped_text(const char* text, float width = 0.0f) {
    if (!text) text = "";
    const float room = width > 0.0f ? width : (std::max)(1.0f, ImGui::GetContentRegionAvail().x);
    std::string lines;
    const bool ready = wrap_for_font(text, room, ImGui::GetFont(), ImGui::GetFontSize(), lines);
    ImGui::PushTextWrapPos(ready ? -1.0f : width > 0.0f ? ImGui::GetCursorPosX() + width : 0.0f);
    ImGui::TextUnformatted(ready ? lines.c_str() : text);
    ImGui::PopTextWrapPos();
}

// A tooltip sizes itself from its contents. Wrapping to the available
// width of that same window can leave just one glyph per line.
inline void show_help_text(const char* text) {
    if (!text || !*text || !ImGui::BeginTooltip()) return;
    const auto& style = ImGui::GetStyle();
    const float room = ImGui::GetMainViewport()->WorkSize.x -
        2.0f * (style.WindowPadding.x + style.DisplaySafeAreaPadding.x) - 32.0f;
    const float wrap = (std::max)(1.0f, (std::min)(25.0f * ImGui::GetFontSize(), room));
    draw_wrapped_text(text, wrap);
    ImGui::EndTooltip();
}

} // namespace bsx::overlay
