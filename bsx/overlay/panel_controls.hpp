// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "overlay.hpp"
#include "bidi_arabic.hpp"
#include "ui_help.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bsx::overlay {
// NewFrame has selected a wheel target but BeginChild has not applied it
// yet. If a nested list was already at its limit, give this tick to the
// nearest scrollable parent. Reversing the wheel still moves the list.
inline void forward_nested_wheel() {
    auto& g = *ImGui::GetCurrentContext();
    auto* child = g.WheelingWindow;
    const float dy = g.IO.MouseWheel;
    if (!child || g.WheelingWindowScrolledFrame != g.FrameCount || !dy ||
        g.IO.KeyCtrl || g.IO.MouseWheelRequestAxisSwap || child->ScrollTarget.y == FLT_MAX ||
        !(child->Flags & ImGuiWindowFlags_ChildWindow) ||
        (child->Flags & ImGuiWindowFlags_Popup)) return;
    auto can_scroll = [dy](const ImGuiWindow* w) {
        return dy < 0 ? w->Scroll.y < w->ScrollMax.y : w->Scroll.y > 0;
    };
    if (can_scroll(child)) return;
    for (auto* p = child->ParentWindow; p; p = p->ParentWindow) {
        if (p->Flags & ImGuiWindowFlags_NoMouseInputs) return;
        if (!(p->Flags & ImGuiWindowFlags_NoScrollWithMouse) && can_scroll(p)) {
            const float step = std::floor((std::min)(5.f*p->FontRefSize, 0.67f*p->InnerRect.GetHeight()));
            ImGui::SetScrollY(p, p->Scroll.y - dy * step);
            return;
        }
        if (!(p->Flags & ImGuiWindowFlags_ChildWindow) || (p->Flags & ImGuiWindowFlags_Popup)) return;
    }
}

namespace panel {

// A label that may take several lines. Arabic comes with its line breaks in place; ImGui wraps the rest.
// Widget IDs keep using the unbroken label, so they don't change with the width.
struct Caption {
    std::string lines;
    const char* begin;
    const char* end;
    float wrap;
    Caption(const char* label, const ShapedUtf8& text, float width)
        : begin(text.c_str()), end(ImGui::FindRenderedTextEnd(begin)), wrap(width) {
        if (!label || width <= 0) return;
        const std::string_view raw(label);
        if (!wrap_for_font(raw.substr(0, raw.find("##")), width, ImGui::GetFont(), ImGui::GetFontSize(), lines)) return;
        begin = lines.c_str();
        end = begin + lines.size();
        wrap = 0;
    }
    Caption(const Caption&) = delete;
    Caption& operator=(const Caption&) = delete;
    ImVec2 size() const { return ImGui::CalcTextSize(begin, end, false, wrap); }
};

inline float scale() { return (std::max)(0.5f, ImGui::GetFontSize() / 15.0f); }
inline void wrap(float width) {
    if (ImGui::GetCurrentWindow()->DC.IsSameLine && ImGui::GetContentRegionAvail().x < width)
        ImGui::NewLine();
}
// Retain the skin's border width (including zero). A brighter stroke
// distinguishes actions from fields without changing the hit rectangle.
inline ImVec4 action_edge() {
    return ImLerp(ImGui::GetStyleColorVec4(ImGuiCol_Border), ImGui::GetStyleColorVec4(ImGuiCol_Text), .20f);
}

inline ImVec4 accent_ink(const ImVec4& c) {
    const auto ink = ui_ink_on(UiColor::rgba(c.x,c.y,c.z));
    return {ink.r, ink.g, ink.b, 1};
}

inline bool button(const char* label) {
    const auto text = shape_imgui_label(label);
    const float s = scale();
    wrap(ImGui::CalcTextSize(text.c_str(), nullptr, true).x + 22*s);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6*s);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {11*s, 6*s});
    ImGui::PushStyleColor(ImGuiCol_Border, action_edge());
    const bool pressed = ImGui::Button(text.c_str());
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return pressed;
}

// InvisibleButton keeps keyboard/gamepad focus, active IDs and disabled
// handling in ImGui. Only the presentation of the switch is custom.
inline bool toggle(const char* label, bool* state) {
    const auto text = shape_imgui_label(label);
    const auto end = ImGui::FindRenderedTextEnd(text.c_str());
    auto size = ImGui::CalcTextSize(text.c_str(), end);
    const float s = scale(), track = 32*s, radius = 9*s;
    wrap(track + (size.x ? 8*s + size.x : 0));
    const float room = (std::max)(1.f, ImGui::GetContentRegionAvail().x - track - 8*s);
    const float wrap_at = size.x > room ? room : 0.f;
    const Caption lines(label, text, wrap_at);
    if (wrap_at) size = lines.size();
    const float width = track + (size.x ? 8*s + (std::min)(room, size.x) : 0);
    const float height = (std::max)({ImGui::GetFrameHeight(), radius*2, size.y});
    const auto p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(text.c_str(), {width, height}, ImGuiButtonFlags_EnableNav);
    if (clicked) *state = !*state;
    if (ImGui::IsItemVisible()) {
        auto* dl = ImGui::GetWindowDrawList();
        const float y = p.y + std::round(height * 0.5f);
        const bool hover = ImGui::IsItemHovered();
        const auto track_col = *state ? ImGuiCol_CheckMark : hover ? ImGuiCol_ButtonHovered : ImGuiCol_Button;
        const auto thumb = *state ? accent_ink(ImGui::GetStyleColorVec4(track_col))
                                  : ImGui::GetStyleColorVec4(ImGuiCol_Text);
        dl->AddRectFilled({p.x, y-radius}, {p.x+track, y+radius}, ImGui::GetColorU32(track_col), radius);
        if (!*state || hover)
            dl->AddRect({p.x, y-radius}, {p.x+track, y+radius},
                        hover ? ImGui::GetColorU32(ImGuiCol_Text) : ImGui::GetColorU32(action_edge()), radius);
        dl->AddCircleFilled({p.x + (*state ? track-radius : radius), y}, radius-2.5f*s,
                            ImGui::GetColorU32(thumb), 24);
        dl->AddText(nullptr, 0, {p.x+track+8*s, y-std::floor(size.y*0.5f)},
                    ImGui::GetColorU32(ImGuiCol_Text), lines.begin, lines.end, lines.wrap);
    }
    return clicked;
}

inline bool section(const char* label, bool initial) {
    const auto text = shape_imgui_label(label);
    const auto id = ImGui::GetID(text.c_str());
    auto* storage = ImGui::GetStateStorage();
    // When the wide layout reveals a group, keep its controls visible on
    // the way back to one column. An explicit click always wins.
    const int saved = storage->GetInt(id, -1);
    bool expanded = saved < 0 ? initial : saved != 0;
    if (saved < 0 && expanded) storage->SetBool(id, true);
    const float s = scale();
    const float width = (std::max)(1.0f, ImGui::GetContentRegionAvail().x);
    const float room = (std::max)(1.f, width-38*s);
    const Caption lines(label, text, room);
    const auto size = lines.size();
    const float h = (std::max)(std::round(32*s), size.y+10*s);
    const auto p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton(text.c_str(), {width,h}, ImGuiButtonFlags_EnableNav)) {
        expanded = !expanded;
        storage->SetBool(id, expanded);
    }
    if (!ImGui::IsItemVisible()) return expanded;
    auto* dl = ImGui::GetWindowDrawList();
    const float mid = p.y+h*0.5f, x = p.x+width-17*s;
    const auto ink = ImGui::GetColorU32(expanded ? ImGuiCol_CheckMark : ImGuiCol_TextDisabled);
    const auto bg = ImGui::IsItemHovered() ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg;
    dl->AddRectFilled(p, {p.x+width,p.y+h}, ImGui::GetColorU32(bg), 6*s);
    if (expanded) dl->AddRectFilled({p.x+3*s,mid-7*s}, {p.x+6*s,mid+7*s}, ink, 2*s);
    const float d = expanded ? -2*s : 2*s;
    dl->AddLine({x-4*s,mid-d}, {x,mid+d}, ink, 1.6f*s);
    dl->AddLine({x,mid+d}, {x+4*s,mid-d}, ink, 1.6f*s);
    dl->AddText(nullptr, 0, {p.x+12*s, mid-size.y*0.5f}, ImGui::GetColorU32(ImGuiCol_Text),
                lines.begin, lines.end, lines.wrap);
    return expanded;
}

// Keep the start of tracks and pickers aligned down a settings column.
inline float label_column(float width, float caption, float s) {
    return (std::max)(caption+10*s, (std::min)(168*s, width*0.37f));
}

// Paint only the space between rows. Submitting a separator item here
// would consume pending widths, change hit testing and grow long panels.
inline void row_divider(float opacity, bool grid) {
    auto* w = ImGui::GetCurrentWindow();
    if (w->SkipItems || w->DC.IsSameLine) return;
    const auto& style = ImGui::GetStyle();
    const float gap = grid ? style.CellPadding.y : style.ItemSpacing.y * .5f;
    if (gap < .5f) return;
    const auto p = ImGui::GetCursorScreenPos();
    const float y = std::floor(p.y-gap);
    const float right = std::floor(p.x + ImGui::GetContentRegionAvail().x);
    if (y >= w->ClipRect.Min.y && y < w->ClipRect.Max.y && right > p.x)
        w->DrawList->AddRectFilled({p.x,y}, {right,y+1}, ImGui::GetColorU32(ImGuiCol_Border,opacity));
}

inline bool combo(const char* label, int* value, const char* items) {
    const auto text = shape_imgui_label(label);
    const auto options = shape_imgui_items_nul(items);
    const float s = scale();
    const float caption = ImGui::CalcTextSize(text.c_str(),nullptr,true).x;
    const bool exact = (ImGui::GetCurrentContext()->NextItemData.HasFlags & ImGuiNextItemDataFlags_HasWidth) != 0;
    const float width = (std::max)(1.0f, exact ? ImGui::CalcItemWidth() : ImGui::GetContentRegionAvail().x);
    const float column = label_column(width,caption,s);
    const bool above = width < column + 112*s;
    ImGui::PushID(text.c_str());
    ImGui::BeginGroup();
    if (caption > 0) {
        ImGui::AlignTextToFramePadding();
        const Caption lines(label, text, caption > width ? width : 0.f);
        if (lines.wrap) ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+width);
        ImGui::TextUnformatted(lines.begin, lines.end);
        if (lines.wrap) ImGui::PopTextWrapPos();
        if (!above) ImGui::SameLine(0,column-caption);
    }
    const float lead = caption > 0 && !above ? column : 0;
    ImGui::SetNextItemWidth((std::max)(12*s,width-lead));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6*s);
    const bool changed = ImGui::Combo("##choice",value,options.c_str());
    ImGui::PopStyleVar();
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

// Retain native sliding, arrow keys and Ctrl+click numeric input. A separate
// value column stays readable even when the thumb is at the midpoint.
inline bool slider_as(const char* label, float* value, float lo, float hi, const char* format) {
    const auto text = shape_imgui_label(label);
    const auto end = ImGui::FindRenderedTextEnd(text.c_str());
    const float s = scale(), h = ImGui::GetFrameHeight();
    const bool exact = (ImGui::GetCurrentContext()->NextItemData.HasFlags & ImGuiNextItemDataFlags_HasWidth) != 0;
    const float width = (std::max)(1.0f, exact ? ImGui::CalcItemWidth() : ImGui::GetContentRegionAvail().x);
    char val[48]{};
    auto measure = [&](float v) {
        std::snprintf(val, sizeof(val), format, double(v));
        return ImGui::CalcTextSize(val).x;
    };
    float field = (std::max)({50*s,measure(lo)+12*s,measure(hi)+12*s});
    const float caption = ImGui::CalcTextSize(text.c_str(), end).x;
    const bool stacked = caption > 0 && (width < 285*s || caption > width*0.40f);
    const float left = stacked || caption == 0 ? 0 : label_column(width,caption,s);
    const auto origin = ImGui::GetCursorScreenPos();
    const bool multiline = stacked && caption > width;
    const Caption lines(label, text, multiline ? width : 0.f);
    const float label_height = multiline ? lines.size().y
                                         : ImGui::GetTextLineHeight();
    const float top = stacked ? label_height+2*s : 0;
    if (width-left-field < 55*s) field = 0;
    const float bar = (std::max)(1.0f, width-left-field);
    ImGui::PushID(text.c_str());
    const ImGuiID id = ImGui::GetID("##level");
    const bool typing = ImGui::TempInputIsActive(id);
    ImGui::BeginGroup();
    ImGui::SetCursorScreenPos({origin.x+left,origin.y+top});
    ImGui::SetNextItemWidth(bar);
    constexpr ImVec4 empty(0,0,0,0);
    if (!typing) {
        for (auto col : {ImGuiCol_FrameBg,ImGuiCol_FrameBgHovered,ImGuiCol_FrameBgActive,
                         ImGuiCol_SliderGrab,ImGuiCol_SliderGrabActive,ImGuiCol_Text})
            ImGui::PushStyleColor(col, empty);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 12*s);
    const bool changed = ImGui::SliderFloat("##level", value, lo, hi, format, ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopStyleVar(2);
    if (!typing) ImGui::PopStyleColor(6);
    auto* dl = ImGui::GetWindowDrawList();
    const bool hover = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    const float mid = origin.y+top+std::round(h*0.5f);
    const float inset = (std::min)(bar*0.5f, 6*s+2);
    const float x = origin.x+left+inset, right = origin.x+left+bar-inset;
    if (!ImGui::TempInputIsActive(id) && ImGui::IsItemVisible()) {
        const float t = hi != lo ? std::clamp((*value-lo)/(hi-lo), 0.0f, 1.0f) : 0;
        const float thumb = x + (right-x)*t;
        const auto accent = ImGui::GetColorU32(active ? ImGuiCol_SliderGrabActive : ImGuiCol_SliderGrab);
        // A pale high-contrast field border can be as bright as the
        // filled track. Leave a luminance step before the yellow thumb.
        const auto& rail = ImGui::GetStyleColorVec4(ImGuiCol_Border);
        dl->AddRectFilled({x,mid-2*s}, {right,mid+2*s}, ImGui::GetColorU32(ImGuiCol_Border, rail.y > .6f ? .52f : 1.f), 2*s);
        dl->AddRectFilled({x,mid-2*s}, {thumb,mid+2*s}, accent, 2*s);
        dl->AddCircleFilled({thumb,mid}, (hover || active ? 7 : 6)*s, accent, 24);
        const auto center = accent_ink(ImGui::GetStyleColorVec4(active ? ImGuiCol_SliderGrabActive : ImGuiCol_SliderGrab));
        dl->AddCircleFilled({thumb,mid}, 3.5f*s, ImGui::GetColorU32(center), 24);
    }
    if (multiline)
        dl->AddText(nullptr, 0, origin, ImGui::GetColorU32(ImGuiCol_Text),
                    lines.begin, lines.end, lines.wrap);
    else if (caption > 0)
        ImGui::RenderTextClipped(origin, {origin.x+(stacked ? width : left-5*s), origin.y+(stacked ? top : h)},
                                 text.c_str(), end, nullptr, {0,0.5f});
    if (field > 0 && !ImGui::TempInputIsActive(id)) {
        const float value_width = measure(*value);
        const float edge = origin.x+width;
        dl->AddText({edge-value_width,mid-ImGui::GetFontSize()*0.5f},
                    ImGui::GetColorU32(active || hover ? ImGuiCol_CheckMark : ImGuiCol_Text),val);
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({width,h+top});
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}
inline bool slider(const char* label, float* value, float lo, float hi) {
    return slider_as(label, value, lo, hi, "%.2f");
}
inline bool slider_int(const char* label, int* value, int lo, int hi, const char* format) {
    std::string whole = format && *format ? format : "%d";
    if (const auto at = whole.find("%d"); at != whole.npos) whole.replace(at, 2, "%.0f");
    float v = static_cast<float>(*value);
    const bool changed = slider_as(label, &v, static_cast<float>(lo), static_cast<float>(hi), whole.c_str());
    *value = static_cast<int>(std::lround(v));
    return changed;
}

inline int list(const PanelListView& view) {
    const auto& cache = view.cache;
    const auto& style = ImGui::GetStyle();
    const float s = view.scale;
    const float width = (std::max)(1.0f, view.width > 0 ? view.width : ImGui::GetContentRegionAvail().x);
    const bool categories = cache.categories.size() > 1;
    const float gap = style.ItemSpacing.x;
    const float category_width = categories ? std::clamp(width*0.39f, 124*s, 208*s) : 0;
    const bool inline_tools = width >= (categories ? 590 : 430)*s;
    const auto origin = ImGui::GetCursorScreenPos();
    ImGui::BeginGroup();
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6*s);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8*s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {7*s, 7*s});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {9*s, 6*s});
    const float line = ImGui::GetFrameHeight();
    const float title_width = inline_tools && (view.query || categories) ? width*0.34f : width;
    ImGui::Dummy({title_width, line});
    if (inline_tools && (view.query || categories)) ImGui::SameLine();
    bool reset = false;
    if (view.query) {
        const float free = width - (ImGui::GetCursorScreenPos().x-origin.x);
        const bool split = categories && free >= 256*s;
        ImGui::SetNextItemWidth((std::max)(1.0f, free - (split ? gap+category_width : 0)));
        reset = ImGui::InputTextWithHint("##find", shape_imgui_text(tr(view.lang, StrId::WidgetSearch)).c_str(),
                                        view.query, view.capacity);
        if (split) ImGui::SameLine();
    }
    if (categories) {
        const auto all = tr(view.lang, StrId::WidgetAllCategories);
        const auto category = [&](int i) { return i ? cache.categories[size_t(i-1)].c_str() : all; };
        ImGui::SetNextItemWidth((std::max)(1.0f, width-(ImGui::GetCursorScreenPos().x-origin.x)));
        if (ImGui::BeginCombo("##category", shape_imgui_text(category(view.category)).c_str())) {
            for (int i = 0; i <= static_cast<int>(cache.categories.size()); ++i) {
                ImGui::PushID(i);
                if (ImGui::Selectable(shape_imgui_label(category(i)).c_str(), i == view.category)) {
                    view.category = i;
                    reset = true;
                }
                if (i == view.category) ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
    }

    std::vector<int> matches;
    matches.reserve(cache.items.size());
    const std::string_view query = view.query ? view.query : "";
    for (size_t i = 0; i < cache.items.size(); ++i) {
        const auto& item = cache.items[i];
        if (view.category && item.category != cache.categories[size_t(view.category-1)]) continue;
        if (!query.empty() && !view.contains(item.label, query) && !view.contains(item.category, query)) continue;
        matches.push_back(int(i));
    }

    const auto title = shape_imgui_text(view.title);
    const auto count = matches.size() == cache.items.size() ? std::to_string(matches.size())
        : std::to_string(matches.size()) + " / " + std::to_string(cache.items.size());
    const float count_w = ImGui::CalcTextSize(count.c_str()).x;
    const float label_w = (std::max)(1.0f, title_width-count_w-8*s);
    const float label_end = (std::min)(label_w,ImGui::CalcTextSize(title.c_str()).x);
    ImGui::RenderTextClipped(origin, {origin.x+label_w, origin.y+line}, title.c_str(), nullptr, nullptr, {0,0.5f});
    ImGui::GetWindowDrawList()->AddText({origin.x+label_end+8*s,origin.y+(line-ImGui::GetFontSize())*0.5f},
        ImGui::GetColorU32(ImGuiCol_TextDisabled),count.c_str());

    const float height = (std::max)(line*2, view.height - (ImGui::GetCursorScreenPos().y-origin.y));
    auto* storage = ImGui::GetStateStorage();
    const ImGuiID version = ImGui::GetID("##list_version");
    if (storage->GetInt(version, -1) != int(cache.version)) {
        storage->SetInt(version,int(cache.version));
        reset = true;
    }
    if (reset) ImGui::SetNextWindowScroll({-1,0});
    int clicked = -1;
    if (ImGui::BeginChild("##items", {width,height}, ImGuiChildFlags_Borders, ImGuiWindowFlags_None)) {
        const float area = ImGui::GetContentRegionAvail().x;
        // Fit as many results as possible, then spend any extra space on
        // legibility. Filtering keeps the row positions and density stable.
        const float baseline = (std::max)(std::round(25*s), ImGui::GetFontSize()+6*s);
        const int rows_fit = (std::max)(1, int((height-14*s)/(baseline+2*s)));
        const int total = (std::max)(1,int(cache.items.size()));
        const int cols = std::clamp((total+rows_fit-1)/rows_fit,1,std::clamp(int(area/(286*s)),1,4));
        const int rows = (total+cols-1)/cols;
        const float cell = (std::max)(1.0f, (area-gap*(cols-1))/cols);
        const float row = std::clamp(std::floor((height-14*s)/rows-2*s), baseline, (std::max)(baseline,36*s));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap,2*s});
        if (matches.empty()) ImGui::TextDisabled("%s", shape_imgui_text(tr(view.lang, StrId::WidgetNoMatchingItems)).c_str());
        ImGuiListClipper clip;
        clip.Begin((int(matches.size()) + cols-1) / cols, row+2*s);
        while (clip.Step()) {
            for (int r = clip.DisplayStart; r < clip.DisplayEnd; ++r) {
                for (int c = 0; c < cols && r*cols+c < int(matches.size()); ++c) {
                    const int raw = matches[size_t(r*cols+c)];
                    const auto& item = cache.items[size_t(raw)];
                    if (c) ImGui::SameLine();
                    ImGui::PushID(raw);
                    const bool selected = raw == view.selected;
                    const auto p = ImGui::GetCursorScreenPos();
                    if (ImGui::InvisibleButton("##row", {cell,row}, ImGuiButtonFlags_EnableNav)) clicked = raw;
                    const bool hover = ImGui::IsItemHovered();
                    const auto name = shape_imgui_text(item.label.c_str());
                    const auto cat = shape_imgui_text(item.category.c_str());
                    auto* dl = ImGui::GetWindowDrawList();
                    if (selected || hover) {
                        dl->AddRectFilled(p, {p.x+cell,p.y+row},
                            ImGui::GetColorU32(hover ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBgActive),5*s);
                        if (selected) dl->AddRectFilled({p.x,p.y+4*s},{p.x+3*s,p.y+row-4*s},
                                                        ImGui::GetColorU32(ImGuiCol_CheckMark),2*s);
                    }
                    const float text_w = ImGui::CalcTextSize(name.c_str()).x;
                    const float cat_w = ImGui::CalcTextSize(cat.c_str()).x;
                    const bool detail = view.category == 0 && cat_w > 0;
                    const bool fits = text_w + cat_w + 32*s < cell;
                    ImGui::RenderTextClipped({p.x+9*s,p.y}, {p.x+cell-6*s,p.y+row},
                                             name.c_str(),nullptr,nullptr,{0,0.5f});
                    if (detail && fits)
                        dl->AddText({p.x+cell-cat_w-8*s,p.y+(row-ImGui::GetFontSize())*0.5f},
                                    ImGui::GetColorU32(ImGuiCol_TextDisabled),cat.c_str());
                    if (hover && (!fits || text_w > cell-16*s))
                        show_help_text((detail ? item.label + "   /   " + item.category : item.label).c_str());
                    ImGui::PopID();
                }
            }
        }
        ImGui::PopStyleVar();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(4);
    ImGui::EndGroup();
    return clicked;
}

// Wrap whole tabs rather than shrinking their captions or hiding the last
// panels behind scroll arrows. Bound the text measure on ultrawide windows.
inline int tabs(const std::vector<std::string>& labels, int active, float s) {
    const float gap = std::round(4*s);
    const float avail = (std::max)(1.0f, ImGui::GetContentRegionAvail().x);
    const float height = std::round(30*s);
    const float pad = std::round(10*s);
    std::vector<float> widths;
    for (const auto& label : labels) {
        const auto text = shape_imgui_label(label.c_str());
        widths.push_back((std::min)(avail,std::ceil(ImGui::CalcTextSize(text.c_str(), nullptr, true).x+2*pad)));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6*s);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {pad, 4*s});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::GetStyleColorVec4(ImGuiCol_TabHovered));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::GetStyleColorVec4(ImGuiCol_TabSelected));
    for (size_t first = 0; first < labels.size();) {
        float used = widths[first];
        size_t end = first + 1;
        while (end < widths.size() && used+gap+widths[end] <= avail) used += gap+widths[end++];
        const float extra = (std::min)(36*s,std::floor((avail-used)/float(end-first)));
        for (size_t i = first; i < end; ++i) {
            if (i != first) ImGui::SameLine(0,gap);
            ImGui::PushID(int(i));
            const bool current = int(i) == active;
            const auto text = shape_imgui_label(labels[i].c_str());
            const float width = widths[i]+extra;
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  ImGui::GetStyleColorVec4(current ? ImGuiCol_TabSelected : ImGuiCol_Tab));
            if (ImGui::Button(text.c_str(), {width,height})) active = int(i);
            if (current) {
                const auto p = ImGui::GetItemRectMin();
                const float y = p.y+height;
                ImGui::GetWindowDrawList()->AddRectFilled({p.x+pad,y-2*s},{p.x+width-pad,y},
                                                            ImGui::GetColorU32(ImGuiCol_CheckMark),s);
            }
            if (ImGui::IsItemHovered() && widths[i] >= avail) show_help_text(labels[i].c_str());
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
        first = end;
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    return active;
}

inline float available_space(float* height) {
    const auto avail = ImGui::GetContentRegionAvail();
    // A second column can expand previously folded sections. Budget for
    // the scrollbar either way, or the extra height undoes the split.
    if (!height) {
        const auto* w = ImGui::GetCurrentWindow();
        return avail.x - (w->ScrollbarY || (w->Flags & ImGuiWindowFlags_NoScrollbar) ? 0.f : ImGui::GetStyle().ScrollbarSize);
    }
    // WorkRect and the cursor already move together with the scroll.
    // Subtracting ScrollY here shrinks the list by the wheel distance,
    // which clamps the parent back to the top on the next frame.
    *height = avail.y;
    return avail.x;
}

} // namespace panel

inline void install_panel_controls(WidgetsV1& ui) {
    ui.button = panel::button;
    ui.checkbox = panel::toggle;
    ui.slider = panel::slider;
    ui.slider_int = panel::slider_int;
    ui.combo = panel::combo;
    ui.action_width = [](const char* label, bool toggle) {
        const auto text = shape_imgui_label(label);
        return ImGui::CalcTextSize(text.c_str(), nullptr, true).x +
            (toggle ? 40 : 22)*panel::scale() + ImGui::GetStyle().ItemSpacing.x;
    };
    ui.collapsing_header = panel::section;
    ui.panel_list = panel::list;
    if (ui.text_wrapped) ui.text = ui.text_wrapped;
    ui.begin_tab_bar = [](const char* id) {
        return ImGui::BeginTabBar(id, ImGuiTabBarFlags_FittingPolicyScroll);
    };
    ui.panel_space = panel::available_space;
    ui.panel_grid = [](int index, int columns, float first) {
        const auto id = "##panel_grid_" + std::to_string(index);
        if (index < 0) ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(6.f * panel::scale(), 0.f));
        const bool begun = ImGui::BeginTable(id.c_str(), columns, ImGuiTableFlags_NoSavedSettings |
                ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX);
        if (index < 0) ImGui::PopStyleVar();
        if (!begun) return false;
        for (int i=0; i<columns; ++i) {
            const bool fixed = !i && first > 0;
            ImGui::TableSetupColumn("", fixed ? ImGuiTableColumnFlags_WidthFixed : ImGuiTableColumnFlags_WidthStretch,
                                    fixed ? first : 1.0f);
        }
        return true;
    };
}

} // namespace bsx::overlay
