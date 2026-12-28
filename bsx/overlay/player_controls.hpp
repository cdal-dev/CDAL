// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "overlay.hpp"
#include "panel_controls.hpp"
#include "bidi_arabic.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace bsx::overlay {

// Draw with the active ImGui palette, font and scale. The standard Button
// remains the single hit target and retains its keyboard focus and ID.
inline void player_symbol(ImDrawList* dl, std::string_view key, ImVec2 origin, float s, ImU32 color) {
    auto p = [&](float x, float y) { return ImVec2(origin.x + x*s, origin.y + y*s); };
    const float weight = 1.35f*s;
    auto line = [&](float x, float y, float u, float v) { dl->AddLine(p(x,y), p(u,v), color, weight); };
    auto box = [&](float x, float y, float u, float v) { dl->AddRect(p(x,y), p(u,v), color, 1.5f*s, 0, weight); };
    auto ring = [&](float x, float y, float r) { dl->AddCircle(p(x,y), r*s, color, 24, weight); };
    if (key == "camera") {
        box(1,4,15,14); ring(8,9,3); line(5,2,11,2);
    } else if (key == "nav_hotkeys" || key == "key") {
        box(0,3,16,13);
        for (int i = 3; i <= 13; i += 3) dl->AddCircleFilled(p(float(i),6.5f), s, color);
        line(4,10,12,10);
    } else if (key == "nav_settings") {
        line(1,5,4,5); ring(6,5,2); line(8,5,15,5);
        line(1,11,8,11); ring(10,11,2); line(12,11,15,11);
    } else if (key == "nav_status") {
        line(1,8,4,8); line(4,8,7,2); line(7,2,10,14); line(10,14,12,8); line(12,8,15,8);
    } else if (key == "nav_log") {
        box(2,1,14,15); line(5,5,11,5); line(5,8,11,8); line(5,11,8,11);
    } else if (key == "nav_player") {
        ring(8,5,3); dl->AddBezierCubic(p(2,15),p(2,7),p(14,7),p(14,15),color,weight);
    } else if (key == "nav_tools" || key == "nav_console") {
        line(2,3,7,8); line(7,8,2,13); line(9,13,15,13);
    } else if (key == "pause") {
        box(3,3,6,13); box(10,3,13,13);
    } else if (key == "resume" || key == "play") {
        dl->AddTriangleFilled(p(4,2), p(14,8), p(4,14), color);
    } else if (key == "hub") {
        box(1,2,15,14); line(6,2,6,14);
    } else if (key == "pop") {
        line(2,4,7,4); line(2,4,2,14); line(2,14,12,14); line(12,14,12,9);
        line(7,9,14,2); line(9,2,14,2); line(14,2,14,7);
    } else if (key == "language") {
        ring(8,8,7); line(1,8,15,8);
        dl->AddBezierCubic(p(8,1),p(4,4),p(4,12),p(8,15),color,weight);
        dl->AddBezierCubic(p(8,1),p(12,4),p(12,12),p(8,15),color,weight);
    } else if (key == "pin" || key == "pin_play" || key == "top_pinned") {
        line(5,2,11,2); line(6,2,6,6); line(10,2,10,6); line(6,6,3,10);
        line(10,6,13,10); line(3,10,13,10); line(8,10,8,15);
    } else if (key == "status") {
        dl->AddCircleFilled(p(8,8), 3.3f*s, color);
    } else {
        box(1,1,6.5f,6.5f); box(9.5f,1,15,6.5f);
        box(1,9.5f,6.5f,15); box(9.5f,9.5f,15,15);
    }
}

inline bool player_button(const char* label, const char* tag, bool active, float scale, const float* tint) {
    const std::string_view key(tag);
    const bool row = key == "mod" || key == "camera";
    const bool nav = key.substr(0,4) == "nav_";
    const bool status = key == "status";
    const bool plain = key == "text"; // no symbol, only the row wrapping
    const bool toolbar = nav || key == "language" || key == "top_pinned" || key == "pin_play";
    const auto text = shape_imgui_label(label);
    const std::string_view view(text.c_str());
    const auto end = view.data() + (std::min)(view.size(), view.find("##"));
    const auto size = ImGui::CalcTextSize(text.c_str(), end);
    const float s = scale;
    const float margin = std::round((row ? 11 : nav ? 8 : 9)*s);
    const float icon = std::round(16*s);
    const float lead = plain ? margin : margin + icon + std::round(7*s);
    const float height = (std::max)(std::round((toolbar ? 32 : row ? 32 : 28)*s), size.y+6*s);
    const float width = row ? ImGui::GetContentRegionAvail().x : std::ceil(lead + size.x + margin);
    if (!row && ImGui::GetContentRegionAvail().x < width && ImGui::GetCursorPosX() > ImGui::GetStyle().WindowPadding.x + 1)
        ImGui::NewLine();
    const auto pos = ImGui::GetCursorScreenPos();
    const bool primary = key == "play" || key == "pin_play" || (key == "resume" && active);
    const auto accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
    const auto ink = primary ? panel::accent_ink(accent) : ImVec4{};
    const auto color = primary ? ImGui::GetColorU32(ink) : tint ? ImGui::GetColorU32(ImVec4(tint[0],tint[1],tint[2],tint[3])) : ImGui::GetColorU32(ImGuiCol_Text);
    const auto mark = !primary && active ? ImGui::GetColorU32(ImGuiCol_CheckMark) : color;
    bool pressed = false;
    if (status) {
        ImGui::Dummy({width,height});
    } else {
        const auto bg = primary ? accent : active ? ImGui::GetStyleColorVec4(ImGuiCol_TabSelected)
            : row ? ImVec4(0,0,0,0) : ImGui::GetStyleColorVec4(nav ? ImGuiCol_Tab : ImGuiCol_Button);
        const auto hover = primary ? ImLerp(accent, ink.x > .5f ? ImVec4(0,0,0,1) : ImVec4(1,1,1,1), .14f)
            : ImGui::GetStyleColorVec4(row || nav ? ImGuiCol_TabHovered : ImGuiCol_ButtonHovered);
        const auto edge = active ? accent : panel::action_edge();
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, std::round(6*s));
        if (row || nav || primary) ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
        ImGui::PushStyleColor(ImGuiCol_Border, edge);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0,0,0,0));
        ImGui::PushStyleColor(ImGuiCol_Button, bg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, primary ? accent : ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        pressed = ImGui::Button(text.c_str(), {width,height});
        ImGui::PopStyleColor(5);
        ImGui::PopStyleVar(row || nav || primary ? 2 : 1);
    }
    if (!ImGui::IsItemVisible()) return pressed;
    auto* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(pos, {pos.x+width, pos.y+height}, true);
    if (!plain) player_symbol(dl, key, {pos.x + margin, pos.y+std::round((height-icon)*.5f)}, s, mark);
    dl->AddText({pos.x + lead, pos.y+std::round((height-size.y)*.5f)}, color, text.c_str(), end);
    dl->PopClipRect();
    return pressed;
}

inline void install_player_controls(WidgetsV1& ui) {
    // Retained panels are still emitted by the mod in the same order. Move
    // both drawing and input while reserving the original slot for neighbours.
    ui.allow_overlap = [](bool begin) {
        if (begin) ImGui::PushItemFlag(ImGuiItemFlags_AllowOverlap, true);
        else ImGui::PopItemFlag();
    };
    ui.begin_offset = [](WidgetSlot& slot, float x, float y) {
        const auto start = ImGui::GetCursorScreenPos();
        const auto extent = ImGui::GetCurrentWindow()->DC.CursorMaxPos;
        slot = {start.x, start.y, extent.x, extent.y};
        ImGui::SetCursorScreenPos({start.x+x, start.y+y});
        ImGui::BeginGroup();
    };
    ui.end_offset = [](const WidgetSlot& slot) {
        const auto item = ImGui::GetCurrentContext()->LastItemData;
        ImGui::EndGroup();
        const auto size = ImGui::GetItemRectSize();
        ImGui::GetCurrentWindow()->DC.CursorMaxPos = {slot.max_x, slot.max_y};
        ImGui::SetCursorScreenPos({slot.x, slot.y});
        ImGui::Dummy(size);
        // Keep a following tooltip attached to the control, not the spacer.
        ImGui::GetCurrentContext()->LastItemData = item;
    };
    ui.panel_space = panel::available_space;
    ui.fits_inline = [](const char* text) {
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        return ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x +
            ImGui::CalcTextSize(shape_imgui_text(text).c_str()).x <= right;
    };
    ui.prepare_panel = install_panel_controls;
    ui.help_text = show_help_text;
    ui.row_divider = panel::row_divider;
    ui.player_button = player_button;
    ui.panel_content_height = [] {
        const auto* w = ImGui::GetCurrentWindow();
        return std::ceil(w->DC.CursorMaxPos.y - w->Pos.y + w->Scroll.y + w->WindowPadding.y + 2.0f);
    };
    ui.panel_tabs = panel::tabs;
    ui.mod_enabled = panel::toggle;
    ui.filter_mods = [](const char* hint, char* buf, size_t capacity) {
        const float s = panel::scale();
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6*s);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10*s,6*s});
        const bool changed = ImGui::InputTextWithHint("##mods_flt", shape_imgui_text(hint).c_str(), buf, capacity);
        ImGui::PopStyleVar(2);
        return changed;
    };
}

} // namespace bsx::overlay
