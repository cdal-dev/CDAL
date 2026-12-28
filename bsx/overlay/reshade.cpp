// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "overlay.hpp"
#include "bidi_arabic.hpp"
#include "hotkey_capture.hpp"
#include "item_width.hpp"
#include "reshade_cursor.hpp"
#include "theme.hpp"
#include <algorithm>
#include <cmath>
#include <Psapi.h>
#include <imgui.h>
#include <reshade_events.hpp>
// Import only the pinned official function-table type, never inline replacements
// for ImGui symbols (the standalone renderer links its own ImGui implementation).
#define RESHADE_API_LIBRARY_EXPORT
#include <reshade_overlay.hpp>
#undef RESHADE_API_LIBRARY_EXPORT

namespace bsx::overlay {
namespace {
const imgui_function_table_19191* table = nullptr;
bool cursor_fallback_logged = false;
thread_local bool g_reset_hud_pos = false;
thread_local float g_hud_vw = 1920.0f, g_hud_vh = 1080.0f;
thread_local int g_disabled_alpha_depth = 0;
thread_local uint64_t g_disabled_alpha_mask = 0;
thread_local bool clamp_item_widths = false;
struct ScopedItemWidthClamp {
    bool prev;
    explicit ScopedItemWidthClamp(bool enable) noexcept : prev(clamp_item_widths) { clamp_item_widths = enable; }
    ~ScopedItemWidthClamp() noexcept { clamp_item_widths = prev; }
};
void fit_labeled_item_width(const char* label) {
    if (!clamp_item_widths || !label || !label[0] || !table ||
        !table->CalcTextSize || !table->GetContentRegionAvail ||
        !table->CalcItemWidth || !table->GetStyle || !table->SetNextItemWidth) {
        return;
    }
    const float label_w = table->CalcTextSize(label, nullptr, true, -1.0f).x;
    if (label_w <= 0.0f) return;
    const float avail_x = table->GetContentRegionAvail().x;
    const float planned_w = table->CalcItemWidth();
    const float fitted = fit_labeled_width(planned_w, avail_x, label_w, table->GetStyle().ItemInnerSpacing.x);
    if (fitted < planned_w) table->SetNextItemWidth(fitted);
}
struct ScopedWindowEnd {
    bool active = false;
    ~ScopedWindowEnd() {
        if (active && table && table->End) table->End();
    }
};
void draw(reshade::api::effect_runtime* runtime) {
    if (!app || app->off || !app->startup.ready()) return;
    try {
        std::unique_lock<std::recursive_mutex> lock(app->mutex, std::try_to_lock);
        if (!lock || app->off) return;
        const auto& io = table->GetIO();
        if (io.DisplaySize.x > 64.0f && io.DisplaySize.y > 64.0f) {
            set_draw_viewport(app->api, io.DisplaySize.x, io.DisplaySize.y);
        }
        const bool menu_open = app->open.load();
        const bool menu_play = menu_open && app->play_through.load(std::memory_order_relaxed);
        const bool menu_interactive = menu_open && !menu_play;
        const bool solo_hide_main = menu_open && app->has_solo_hud.load(std::memory_order_relaxed) &&
                                    !app->solo_show_main.load(std::memory_order_relaxed);
        const bool show_main_window = menu_open && !solo_hide_main;
        const bool want_solo_bar = solo_hide_main && menu_interactive;
        const bool want_hud = menu_open ? app->has_hud.load() : app->has_pinned_hud.load();
        const bool want_toasts = app->has_toasts.load();
        const bool want_draws = app->has_draws.load() || has_active_draws(app->api);
        const bool any_interactive = app->is_interactive();
        if (!any_interactive) {
            app->capturing_hotkey = false;
            app->capture_is_overlay_toggle = false;
        }
        if (!show_main_window && !want_solo_bar && !want_hud && !want_toasts && !want_draws) return;
        // Probe ReShade's active ImGui font for representative glyphs of the active language.
        // ReShade owns its own font atlas (ReShade.ini); fall back Overlay chrome to ENG if missing.
        {
            const uint32_t probe_cp = probe_codepoint_for_locale(app->locale.active_index);
            bool need_fallback = false;
            if (probe_cp != 0u && table->GetFont && table->ImFont_FindGlyphNoFallback) {
                ImFont* cur_font = table->GetFont();
                need_fallback = !cur_font ||
                    table->ImFont_FindGlyphNoFallback(cur_font, static_cast<ImWchar>(probe_cp)) == nullptr;
            }
            if (need_fallback) {
                if (!app->locale.reshade_glyph_fallback) {
                    app->locale.reshade_glyph_fallback = true;
                    app->locale.display_index = 0u;
                    app->force_refresh.store(true, std::memory_order_release);
                    if (!app->locale.reshade_fallback_logged) {
                        app->locale.reshade_fallback_logged = true;
                        const std::string msg = "ReShade font lacks glyphs for " + app->locale.active_code +
                            "; showing English in BSX Overlay (set a Unicode/CJK font in ReShade.ini).";
                        app->log(msg.c_str());
                    }
                }
            } else if (app->locale.reshade_glyph_fallback) {
                app->locale.reshade_glyph_fallback = false;
                app->locale.display_index = app->locale.active_index;
                app->force_refresh.store(true, std::memory_order_release);
            }
        }
        if (any_interactive) runtime->block_input_next_frame();
        const WidgetsV1 widgets{
            [](const char* text) { table->TextUnformatted(shape_imgui_text(text).c_str(), nullptr); },
            [] { table->Separator(); },
            [](const char* label) { return table->CollapsingHeader(shape_imgui_label(label).c_str(), ImGuiTreeNodeFlags_DefaultOpen); },
            [](char* data, size_t size) { return table->InputText("##console", data, size, ImGuiInputTextFlags_EnterReturnsTrue, nullptr, nullptr); },
            [](const char* label) { return table->Button(shape_imgui_label(label).c_str(), ImVec2(0, 0)); },
            [](const char* label, bool* value) { return table->Checkbox(shape_imgui_label(label).c_str(), value); },
            [](const char* label, float* value, float lo, float hi) { const auto s = shape_imgui_label(label); fit_labeled_item_width(s.c_str()); return table->SliderFloat(s.c_str(), value, lo, hi, "%.2f", 0); },
            [](int id) { table->PushID4(id); },
            [] { table->PopID(); },
            [] { table->SameLine(0.0f, -1.0f); },
            [](float frac, const char* ov) { const auto s = shape_imgui_text(ov); table->ProgressBar(frac, ImVec2(-1.0f, 0.0f), (ov && ov[0]) ? s.c_str() : nullptr); },
            [](const char* label, int* cur, const char* items_nul) { const auto s = shape_imgui_label(label); const auto si = shape_imgui_items_nul(items_nul); fit_labeled_item_width(s.c_str()); return table->Combo2(s.c_str(), cur, si.c_str(), -1); },
            [](const char* label, char* data, size_t size) { const auto s = shape_imgui_label(label); fit_labeled_item_width(s.c_str()); return table->InputText(s.c_str(), data, size, ImGuiInputTextFlags_EnterReturnsTrue, nullptr, nullptr); },
            [](const char* label, bool default_open) {
                return table->CollapsingHeader(shape_imgui_label(label).c_str(), default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
            },
            nullptr,
            [](char* data, size_t size, bool (*on_hist)(char*, size_t, int, void*), void* user) {
                struct HistCtx { bool (*fn)(char*, size_t, int, void*); void* u; } hctx{on_hist, user};
                auto cb = [](ImGuiInputTextCallbackData* d) -> int {
                    if (!d || !(d->EventFlag & ImGuiInputTextFlags_CallbackHistory) || !d->UserData) return 0;
                    const auto* c = static_cast<const HistCtx*>(d->UserData);
                    const int dir = d->EventKey == ImGuiKey_UpArrow ? -1 : (d->EventKey == ImGuiKey_DownArrow ? 1 : 0);
                    if (dir != 0 && c->fn && c->fn(d->Buf, static_cast<size_t>(d->BufSize), dir, c->u)) {
                        const int nlen = static_cast<int>(std::strlen(d->Buf));
                        d->BufTextLen = nlen;
                        d->CursorPos = d->SelectionStart = d->SelectionEnd = nlen;
                        d->BufDirty = true;
                    }
                    return 0;
                };
                return table->InputText("##console", data, size,
                    ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory, cb, &hctx);
            },
            [](char* out, size_t cap, bool* cancelled, bool* cleared) {
                return poll_imgui_hotkey_capture(
                    table->GetIO(), [](ImGuiKey k) { return table->IsKeyPressed && table->IsKeyPressed(k, false); },
                    out, cap, cancelled, cleared);
            },
            [](const char* label, float col[4]) {
                const auto s = shape_imgui_label(label);
                fit_labeled_item_width(s.c_str());
                return table->ColorEdit4 && table->ColorEdit4(s.c_str(), col, 0);
            },
            [](const char* str_id) {
                return table->BeginTabBar && table->BeginTabBar(str_id, 0);
            },
            [] {
                if (table->EndTabBar) table->EndTabBar();
            },
            [](const char* label) {
                return table->BeginTabItem && table->BeginTabItem(shape_imgui_label(label).c_str(), nullptr, 0);
            },
            [] {
                if (table->EndTabItem) table->EndTabItem();
            },
            [](const char* str_id, float w, float h, bool border) {
                return table->BeginChild && table->BeginChild(str_id, ImVec2(w, h),
                    border ? ImGuiChildFlags_Borders : ImGuiChildFlags_None, 0);
            },
            [] {
                if (table->EndChild) table->EndChild();
            },
            [](const char* label, bool selected) {
                return table->Selectable && table->Selectable(shape_imgui_label(label).c_str(), selected, 0, ImVec2(0, 0));
            },
            [](float width) {
                if (table->SetNextItemWidth) table->SetNextItemWidth(width);
            },
            [] {
                return table->IsItemHovered && table->IsItemHovered(0);
            },
            [] {
                return table->BeginTooltip && table->BeginTooltip();
            },
            [] {
                if (table->EndTooltip) table->EndTooltip();
            },
            [](const char* label, bool default_open) {
                return table->TreeNodeEx && table->TreeNodeEx(shape_imgui_label(label).c_str(), default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
            },
            [] {
                if (table->TreePop) table->TreePop();
            },
            [](const char* label, float* v, float speed, float vmin, float vmax) {
                const auto s = shape_imgui_label(label);
                fit_labeled_item_width(s.c_str());
                return table->DragFloat && table->DragFloat(s.c_str(), v, speed, vmin, vmax, "%.2f", 0);
            },
            [](const char* label, char* buf, size_t cap, float height) {
                const auto s = shape_imgui_label(label);
                fit_labeled_item_width(s.c_str());
                return table->InputTextMultiline &&
                    table->InputTextMultiline(s.c_str(), buf, cap, ImVec2(0.0f, height), 0, nullptr, nullptr);
            },
            [](const char* str_id, int columns) {
                return table->BeginTable && table->BeginTable(str_id, columns,
                    ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp,
                    ImVec2(0.0f, 0.0f), 0.0f);
            },
            [] {
                if (table->EndTable) table->EndTable();
            },
            [] {
                if (table->TableNextRow) table->TableNextRow(0, 0.0f);
            },
            [] {
                return table->TableNextColumn && table->TableNextColumn();
            },
            [](const char* label) {
                if (table->TableSetupColumn) table->TableSetupColumn(shape_imgui_label(label).c_str(), 0, 0.0f, 0);
            },
            [] {
                if (table->TableHeadersRow) table->TableHeadersRow();
            },
            [](const char* text, const float col[4]) {
                const auto s = shape_imgui_text(text);
                if (col && table->PushStyleColor2 && table->PopStyleColor) {
                    table->PushStyleColor2(ImGuiCol_Text, ImVec4(col[0], col[1], col[2], col[3]));
                    table->TextUnformatted(s.c_str(), nullptr);
                    table->PopStyleColor(1);
                } else {
                    table->TextUnformatted(s.c_str(), nullptr);
                }
            },
            [](int idx, const float col[4]) {
                if (table->PushStyleColor2 && table->PopStyleColor) {
                    const ImVec4 v = col ? ImVec4(col[0], col[1], col[2], col[3]) : ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
                    table->PushStyleColor2(map_overlay_style_color(idx), v);
                }
            },
            [](int count) {
                if (table->PushStyleColor2 && table->PopStyleColor) table->PopStyleColor(count);
            },
            [](const char* label, char* data, size_t size) {
                const auto s = shape_imgui_label(label);
                fit_labeled_item_width(s.c_str());
                return table->InputText && table->InputText(s.c_str(), data, size, 0, nullptr, nullptr);
            },
            [](const char* label, const char* preview) {
                const auto s = shape_imgui_label(label);
                const auto sp = shape_imgui_text(preview);
                fit_labeled_item_width(s.c_str());
                return table->BeginCombo && table->BeginCombo(s.c_str(), sp.c_str(), 0);
            },
            [] {
                if (table->EndCombo) table->EndCombo();
            },
            [] {
                if (table->SetKeyboardFocusHere) table->SetKeyboardFocusHere(0);
            },
            [](const char* label, int* v, int vmin, int vmax, const char* fmt) {
                const auto s = shape_imgui_label(label);
                fit_labeled_item_width(s.c_str());
                return table->SliderInt && table->SliderInt(s.c_str(), v, vmin, vmax, (fmt && fmt[0]) ? fmt : "%d", 0);
            },
            [](const char* text) {
                std::string lines;
                const bool ready = text && table->PushTextWrapPos && table->CalcTextSize && table->GetContentRegionAvail &&
                    wrap_arabic(text, (std::max)(1.0f, table->GetContentRegionAvail().x),
                                [](const char* s) { return table->CalcTextSize(s, nullptr, false, -1.0f).x; }, lines);
                const auto s = ready ? ShapedUtf8{lines.c_str(), {}} : shape_imgui_text(text);
                if (table->PushTextWrapPos && table->PopTextWrapPos) {
                    table->PushTextWrapPos(ready ? -1.0f : 0.0f);
                    table->TextUnformatted(s.c_str(), nullptr);
                    table->PopTextWrapPos();
                } else if (table->TextUnformatted) {
                    table->TextUnformatted(s.c_str(), nullptr);
                }
            },
            [](const char* label) {
                const auto s = shape_imgui_label(label);
                if (table->SeparatorText) {
                    table->SeparatorText(s.c_str());
                } else {
                    if (table->Separator) table->Separator();
                    if (s.c_str()[0] != '\0' && table->TextUnformatted) table->TextUnformatted(s.c_str(), nullptr);
                }
            },
            [] { if (table->Spacing) table->Spacing(); },
            [](float width) { if (table->Indent) table->Indent(width); },
            [](float width) { if (table->Unindent) table->Unindent(width); },
            [](bool disabled) {
                if (table->BeginDisabled && table->EndDisabled) {
                    table->BeginDisabled(disabled);
                } else {
                    const bool pushed = disabled && table->PushStyleVar && table->PopStyleVar;
                    if (pushed) table->PushStyleVar(ImGuiStyleVar_Alpha, 0.55f);
                    if (g_disabled_alpha_depth < 64) {
                        const uint64_t bit = uint64_t{1} << g_disabled_alpha_depth;
                        if (pushed) g_disabled_alpha_mask |= bit;
                        else g_disabled_alpha_mask &= ~bit;
                    }
                    ++g_disabled_alpha_depth;
                }
            },
            [] {
                if (table->BeginDisabled && table->EndDisabled) {
                    table->EndDisabled();
                } else if (g_disabled_alpha_depth > 0) {
                    --g_disabled_alpha_depth;
                    if (g_disabled_alpha_depth < 64) {
                        const uint64_t bit = uint64_t{1} << g_disabled_alpha_depth;
                        if ((g_disabled_alpha_mask & bit) != 0 && table->PopStyleVar) {
                            table->PopStyleVar(1);
                        }
                        g_disabled_alpha_mask &= ~bit;
                    }
                }
            },
            [](const char* str_id, float label_width) {
                if (!table->BeginTable) return false;
                const bool ok = table->BeginTable(str_id, 2,
                    ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings,
                    ImVec2(0.0f, 0.0f), 0.0f);
                if (ok && table->TableSetupColumn) {
                    if (label_width > 0.0f) {
                        table->TableSetupColumn("##fl", ImGuiTableColumnFlags_WidthFixed, label_width, 0);
                        table->TableSetupColumn("##fc", ImGuiTableColumnFlags_WidthStretch, 1.0f, 0);
                    } else {
                        table->TableSetupColumn("##fl", ImGuiTableColumnFlags_WidthStretch, 0.38f, 0);
                        table->TableSetupColumn("##fc", ImGuiTableColumnFlags_WidthStretch, 0.62f, 0);
                    }
                }
                return ok;
            },
            [](int idx, float val) {
                if (table->PushStyleVar) table->PushStyleVar(map_overlay_style_var(idx), val);
            },
            [](int idx, float x, float y) {
                if (table->PushStyleVar2) table->PushStyleVar2(map_overlay_style_var(idx), ImVec2(x, y));
            },
            [](int count) {
                if (count > 0 && table->PopStyleVar) table->PopStyleVar(count);
            },
            [](float scale) {
                if (table->SetWindowFontScale) table->SetWindowFontScale(scale > 0.0f ? scale : 1.0f);
            },
            [](const char* label, float w, float h) {
                return table->Button && table->Button(shape_imgui_label(label).c_str(), ImVec2(w, h));
            },
            [](float frac, float w, float h, const char* ov) {
                if (table->ProgressBar) {
                    const auto s = shape_imgui_text(ov);
                    table->ProgressBar(frac, ImVec2(w, h), (ov && ov[0]) ? s.c_str() : nullptr);
                }
            },
            [](float h) {
                if (table->PushStyleVar2 && table->GetStyle && table->GetFontSize) {
                    const float font_h = table->GetFontSize();
                    const float pad_y = (std::max)(2.0f, (h - font_h) * 0.5f);
                    table->PushStyleVar2(ImGuiStyleVar_FramePadding, ImVec2(table->GetStyle().FramePadding.x, pad_y));
                }
            },
            [] {
                if (table->PopStyleVar) table->PopStyleVar(1);
            }};
        const float vw = io.DisplaySize.x > 0.0f ? io.DisplaySize.x : 1920.0f;
        const float vh = io.DisplaySize.y > 0.0f ? io.DisplaySize.y : 1080.0f;
        app->last_viewport_w = vw;
        app->last_viewport_h = vh;
        // Preview the same DPI used by this backend. Never persist the
        // layout fallback while the host display has no usable size.
        if (io.DisplaySize.x >= 320 && io.DisplaySize.x <= 16384 &&
            io.DisplaySize.y >= 240 && io.DisplaySize.y <= 16384)
            app->observe_viewport(static_cast<int>(vw), static_cast<int>(vh), 96u);
        const float ui_scale = resolve_ui_scale(app->config.ui_scale_pct, 96u, vh);
        app->current_ui_scale = ui_scale;
        if (app->close_solo_requested.exchange(false, std::memory_order_acq_rel)) {
            app->open_solo_owners.clear();
            app->sync_surface_flags();
        }
        const float base_alpha = static_cast<float>(std::clamp(app->config.overlay_alpha, 50, 100)) / 100.0f;
        const bool was_capturing = app->capturing_hotkey;
        const bool reset_now = app->reset_layout_requested;
        if (reset_now) app->reset_layout_requested = false;
        if (show_main_window) {
            bool open = true;
            const float bg_alpha = menu_play
                ? (static_cast<float>(std::clamp(app->config.pinned_alpha, 20, 100)) / 100.0f)
                : base_alpha;
            const ImGuiWindowFlags win_flags = menu_play
                ? (ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing)
                : 0;
            const WindowGeometry geom = reset_now
                ? default_window_geometry(vw, vh, ui_scale)
                : clamp_window_geometry(app->window_geometry, vw, vh, ui_scale);
            const ImGuiCond geom_cond = reset_now ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
            if (table->SetNextWindowPos) table->SetNextWindowPos(ImVec2(geom.x, geom.y), geom_cond, ImVec2(0.0f, 0.0f));
            if (table->SetNextWindowSize) table->SetNextWindowSize(ImVec2(geom.w, geom.h), geom_cond);
            if (table->SetNextWindowBgAlpha) table->SetNextWindowBgAlpha(bg_alpha);
            ScopedReShadeTheme<imgui_function_table_19191> theme_guard(table, app->config.theme, ui_scale, bg_alpha);
            {
                ScopedWindowEnd win_guard{true};
                const std::string raw_title = std::string(tr(app->locale.display_index, StrId::WindowTitle)) + "###BSX status";
                const auto win_title = shape_imgui_label(raw_title.c_str());
                if (table->Begin(win_title.c_str(), menu_play ? nullptr : &open, win_flags)) {
                    if (menu_interactive && table->GetWindowPos && table->GetWindowSize) {
                        const ImVec2 pos = table->GetWindowPos();
                        const ImVec2 sz = table->GetWindowSize();
                        if (std::isfinite(pos.x) && std::isfinite(pos.y) && std::isfinite(sz.x) && std::isfinite(sz.y) &&
                            sz.x >= 260.0f && sz.y >= 180.0f) {
                            const bool changed = !app->window_geometry.valid ||
                                std::fabs(pos.x - app->window_geometry.x) > 1.5f ||
                                std::fabs(pos.y - app->window_geometry.y) > 1.5f ||
                                std::fabs(sz.x - app->window_geometry.w) > 1.5f ||
                                std::fabs(sz.y - app->window_geometry.h) > 1.5f;
                            if (changed) {
                                app->window_geometry = {true, pos.x, pos.y, sz.x, sz.y};
                                app->hud_positions_dirty = true;
                            }
                        }
                    }
                    ScopedItemWidthClamp clamp(true);
                    replay_ui(*app, widgets);
                }
            }
            if (!open) {
                app->open = false;
                app->play_through = false;
                app->solo_show_main = false;
                app->clear_input = true;
                app->capturing_hotkey = false;
            } else {
                const bool popup_open = table->IsPopupOpen && table->IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
                const bool esc_pressed = table->IsKeyPressed && table->IsKeyPressed(ImGuiKey_Escape, false);
                const bool f_pressed = table->IsKeyPressed && table->IsKeyPressed(ImGuiKey_F, false);
                if (should_esc_close_overlay(menu_interactive, io.WantTextInput, popup_open, was_capturing, esc_pressed)) {
                    apply_esc_close(*app);
                } else if (menu_interactive && app->active_tab == 1 && !was_capturing && !popup_open &&
                           io.KeyCtrl && f_pressed) {
                    app->focus_mods_search = true;
                }
            }
        }
        if (want_solo_bar) {
            const float vw = table->GetIO().DisplaySize.x > 0.0f ? table->GetIO().DisplaySize.x : 1920.0f;
            const float pill_x = (std::max)(vw - 16.0f, 16.0f);
            table->SetNextWindowBgAlpha(0.90f);
            table->SetNextWindowPos(ImVec2(pill_x, 16.0f), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
            const ImGuiWindowFlags pill_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_NoNav | ImGuiWindowFlags_AlwaysAutoResize |
                ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings;
            {
                ScopedWindowEnd pill_guard{true};
                if (table->Begin("###BSX solo bar", nullptr, pill_flags)) {
                    const std::string raw_menu = std::string(tr(app->locale.display_index, StrId::OverlayShowBsxMenu)) + "##solo_show_main";
                    const auto menu_lbl = shape_imgui_label(raw_menu.c_str());
                    if (table->Button(menu_lbl.c_str(), ImVec2(0, 0))) {
                        app->solo_show_main.store(true, std::memory_order_relaxed);
                        app->force_refresh.store(true, std::memory_order_release);
                    }
                    table->SameLine(0.0f, -1.0f);
                    if (table->Button("X##solo_close", ImVec2(0, 0))) {
                        app->open = false;
                        app->play_through = false;
                        app->solo_show_main = false;
                        app->clear_input = true;
                        app->capturing_hotkey = false;
                    }
                }
            }
        }
        if (want_hud) {
            ScopedReShadeTheme<imgui_function_table_19191> theme_guard(table, app->config.theme, ui_scale, base_alpha);
            auto begin_hud_v2 = [](const HudWindowSpec& spec, float* out_x, float* out_y,
                                   float* out_w, float* out_h) -> bool {
                table->SetNextWindowBgAlpha(spec.alpha);
                const ImGuiCond pcond = (g_reset_hud_pos || spec.force_pos) ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
                const ImGuiCond scond = (g_reset_hud_pos || spec.force_size) ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
                const float safe_x = spec.x >= 0.0f ? (std::min)(spec.x, (std::max)(0.0f, g_hud_vw - 80.0f)) : 24.0f;
                const float safe_y = spec.y >= 0.0f ? (std::min)(spec.y, (std::max)(0.0f, g_hud_vh - 48.0f)) : 24.0f;
                table->SetNextWindowPos(ImVec2(safe_x, safe_y), pcond, ImVec2(0, 0));
                const bool explicit_size = spec.w >= 120.0f || spec.h >= 60.0f;
                if (explicit_size && table->SetNextWindowSize) {
                    const float req_w = spec.w > 0.0f ? spec.w : 420.0f;
                    const float req_h = spec.h > 0.0f ? spec.h : 320.0f;
                    const float cw = (std::min)(req_w, g_hud_vw > 0.0f ? g_hud_vw : req_w);
                    const float ch = (std::min)(req_h, g_hud_vh > 0.0f ? g_hud_vh : req_h);
                    table->SetNextWindowSize(ImVec2(cw, ch), scond);
                }
                ImGuiWindowFlags flags = ImGuiWindowFlags_NoFocusOnAppearing;
                if (spec.no_title_bar) flags |= ImGuiWindowFlags_NoTitleBar;
                if (!spec.interactive) {
                    flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav;
                } else if (!spec.resizable) {
                    flags |= ImGuiWindowFlags_NoResize;
                }
                if (!spec.resizable && !explicit_size) {
                    flags |= ImGuiWindowFlags_AlwaysAutoResize;
                }
                const auto shaped = shape_imgui_label(spec.title);
                const bool ok = table->Begin(shaped.c_str(), spec.interactive ? spec.open_flag : nullptr, flags);
                if (ok) {
                    clamp_item_widths = explicit_size;
                    if (out_x && out_y && table->GetWindowPos) {
                        const ImVec2 pos = table->GetWindowPos();
                        *out_x = pos.x;
                        *out_y = pos.y;
                    }
                    if (out_w && out_h && table->GetWindowSize) {
                        const ImVec2 sz = table->GetWindowSize();
                        *out_w = sz.x;
                        *out_h = sz.y;
                    }
                }
                return ok;
            };
            auto end_hud = [] { clamp_item_widths = false; table->End(); };
            g_reset_hud_pos = reset_now;
            g_hud_vw = vw > 0.0f ? vw : 1920.0f;
            g_hud_vh = vh > 0.0f ? vh : 1080.0f;
            draw_hud_panels_v2(*app, widgets, begin_hud_v2, end_hud);
            g_reset_hud_pos = false;
            if (!show_main_window && any_interactive) {
                const bool popup_open = table->IsPopupOpen && table->IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
                const bool esc_pressed = table->IsKeyPressed && table->IsKeyPressed(ImGuiKey_Escape, false);
                if (should_esc_close_overlay(any_interactive, io.WantTextInput, popup_open, was_capturing, esc_pressed)) {
                    apply_esc_close(*app);
                }
            }
        }
        if (want_toasts) {
            ScopedReShadeTheme<imgui_function_table_19191> theme_guard(table, app->config.theme, ui_scale, base_alpha);
            auto begin_toast = [](const char* id, float alpha, float right_x, float y, float* out_h) -> bool {
                table->SetNextWindowBgAlpha(alpha);
                table->SetNextWindowPos(ImVec2(right_x, y), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
                const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav |
                    ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
                const bool ok = table->Begin(id, nullptr, flags);
                if (ok && out_h && table->GetWindowHeight) *out_h = table->GetWindowHeight();
                return ok;
            };
            auto text_line = [](uint32_t level, const char* text) {
                const auto shaped = shape_imgui_text(text);
                if (table->PushStyleColor2 && table->PopStyleColor) {
                    table->PushStyleColor2(ImGuiCol_Text, toast_level_color(level));
                    table->TextUnformatted(shaped.c_str(), nullptr);
                    table->PopStyleColor(1);
                } else {
                    table->TextUnformatted(shaped.c_str(), nullptr);
                }
            };
            auto end_toast = [] { table->End(); };
            draw_toasts(*app, begin_toast, text_line, end_toast, vw);
        }
        if (want_draws && table->GetForegroundDrawList) {
            snapshot_draws_into(app->api, app->model.draws);
            app->has_draws.store(!app->model.draws.empty(), std::memory_order_relaxed);
            const ForegroundDrawApi fg{
                [](float x1, float y1, float x2, float y2, uint32_t col, float th) {
                    auto* dl = table->GetForegroundDrawList(nullptr);
                    if (dl && table->ImDrawList_AddLine) table->ImDrawList_AddLine(dl, ImVec2(x1, y1), ImVec2(x2, y2), col, th);
                },
                [](float x1, float y1, float x2, float y2, uint32_t col, bool filled, float th) {
                    auto* dl = table->GetForegroundDrawList(nullptr);
                    if (!dl) return;
                    if (filled && table->ImDrawList_AddRectFilled) table->ImDrawList_AddRectFilled(dl, ImVec2(x1, y1), ImVec2(x2, y2), col, 0.0f, 0);
                    else if (!filled && table->ImDrawList_AddRect) table->ImDrawList_AddRect(dl, ImVec2(x1, y1), ImVec2(x2, y2), col, 0.0f, 0, th);
                },
                [](float cx, float cy, float r, uint32_t col, bool filled, float th) {
                    auto* dl = table->GetForegroundDrawList(nullptr);
                    if (!dl) return;
                    if (filled && table->ImDrawList_AddCircleFilled) table->ImDrawList_AddCircleFilled(dl, ImVec2(cx, cy), r, col, 0);
                    else if (!filled && table->ImDrawList_AddCircle) table->ImDrawList_AddCircle(dl, ImVec2(cx, cy), r, col, 0, th);
                },
                [](float x, float y, uint32_t col, const char* txt) {
                    auto* dl = table->GetForegroundDrawList(nullptr);
                    if (dl && table->ImDrawList_AddText) {
                        const auto shaped = shape_imgui_text(txt);
                        table->ImDrawList_AddText(dl, ImVec2(x, y), col, shaped.c_str(), nullptr);
                    }
                },
                [](float x, float y, uint32_t col, float scale, const char* txt) {
                    auto* dl = table->GetForegroundDrawList(nullptr);
                    if (!dl) return;
                    const auto shaped = shape_imgui_text(txt);
                    if (scale > 0.0f && scale != 1.0f && table->ImDrawList_AddText2 &&
                        table->GetFont && table->GetFontSize) {
                        if (ImFont* font = table->GetFont()) {
                            const float base = table->GetFontSize();
                            if (base > 0.0f) {
                                table->ImDrawList_AddText2(dl, font, base * scale, ImVec2(x, y), col, shaped.c_str(), nullptr, 0.0f, nullptr);
                                return;
                            }
                        }
                    }
                    if (table->ImDrawList_AddText) table->ImDrawList_AddText(dl, ImVec2(x, y), col, shaped.c_str(), nullptr);
                },
                [](float x1, float y1, float x2, float y2, float x3, float y3, uint32_t col, bool filled, float th) {
                    auto* dl = table->GetForegroundDrawList(nullptr);
                    if (!dl) return;
                    if (filled && table->ImDrawList_AddTriangleFilled)
                        table->ImDrawList_AddTriangleFilled(dl, ImVec2(x1, y1), ImVec2(x2, y2), ImVec2(x3, y3), col);
                    else if (!filled && table->ImDrawList_AddTriangle)
                        table->ImDrawList_AddTriangle(dl, ImVec2(x1, y1), ImVec2(x2, y2), ImVec2(x3, y3), col, th);
                },
                nullptr,
                [](float x, float y, uint32_t col, float scale, uint8_t, uint8_t text_style, const char* txt) {
                    auto* dl = table->GetForegroundDrawList(nullptr);
                    if (!dl || !txt || !txt[0]) return;
                    const auto shaped = shape_imgui_text(txt);
                    const char* draw_txt = shaped.c_str();
                    ImFont* font = table->GetFont ? table->GetFont() : nullptr;
                    const float base = table->GetFontSize ? table->GetFontSize() : 14.0f;
                    const float px = (base > 0.0f ? base : 14.0f) * (scale > 0.0f ? scale : 1.0f);
                    auto emit = [&](float px_x, float px_y, uint32_t c) {
                        if (font && px > 0.0f && table->ImDrawList_AddText2) {
                            table->ImDrawList_AddText2(dl, font, px, ImVec2(px_x, px_y), c, draw_txt, nullptr, 0.0f, nullptr);
                        } else if (table->ImDrawList_AddText) {
                            table->ImDrawList_AddText(dl, ImVec2(px_x, px_y), c, draw_txt, nullptr);
                        }
                    };
                    if (text_style == BSX_LUA_TEXT_STYLE_SHADOW ||
                        text_style == BSX_LUA_TEXT_STYLE_OUTLINE ||
                        text_style == BSX_LUA_TEXT_STYLE_HEAVY_OUTLINE) {
                        const uint32_t a_ch = (col >> 24) & 0xFFu;
                        const uint32_t out_col = (a_ch << 24);
                        if (text_style == BSX_LUA_TEXT_STYLE_SHADOW) {
                            const float off = (std::max)(1.0f, (std::min)(3.0f, px * 0.08f));
                            emit(x + off, y + off, (((a_ch * 235u) / 255u) << 24));
                        } else if (text_style == BSX_LUA_TEXT_STYLE_OUTLINE) {
                            const float o = (std::max)(1.0f, (std::min)(2.2f, px * 0.08f));
                            static constexpr float kDirs[8][2] = {
                                {-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}
                            };
                            for (const auto& d : kDirs) emit(x + d[0] * o, y + d[1] * o, out_col);
                            emit(x + o, y + o + 1.0f, out_col);
                        } else {
                            const float o2 = (std::max)(2.0f, (std::min)(3.4f, px * 0.13f));
                            const float o1 = o2 * 0.55f;
                            static constexpr float kOuter[8][2] = {
                                {-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}
                            };
                            static constexpr float kInner[4][2] = {
                                {0, -1}, {-1, 0}, {1, 0}, {0, 1}
                            };
                            for (const auto& d : kOuter) emit(x + d[0] * o2, y + d[1] * o2, out_col);
                            for (const auto& d : kInner) emit(x + d[0] * o1, y + d[1] * o1, out_col);
                            emit(x + o2 * 0.6f, y + o2 + 1.0f, out_col);
                        }
                    }
                    emit(x, y, col);
                },
            };
            draw_script_primitives(*app, fg);
        }
        // ReShade owns this ImGui context. Query the same frame and function
        // table used for replay, after all interactive items have been drawn.
        const bool hovered = any_interactive && (table->IsWindowHovered(ImGuiHoveredFlags_AnyWindow) ||
                                                 table->IsAnyItemHovered() || table->IsAnyItemActive());
        app->publish_pointer(io.MousePos.x, io.MousePos.y, io.MouseDown, hovered);
        // Replay can close the window or switch to Play. Draw last so script
        // primitives never cover the pointer, even with no active script HUD.
        if (any_interactive) {
            CURSORINFO ci{sizeof ci};
            const bool os_visible = GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) != 0 && ci.hCursor != nullptr;
            if (draw_reshade_cursor(*table, app->is_interactive(), os_visible) && !cursor_fallback_logged) {
                cursor_fallback_logged = true;
                app->log("ReShade cursor fallback active (ImGui table 19191, copied IO).");
            }
        }
    } catch (...) { app->disable("off: ReShade overlay callback exception"); }
}
void callback(reshade::api::effect_runtime* runtime) {
    if (!guarded([](void* p) { draw(static_cast<reshade::api::effect_runtime*>(p)); }, runtime) && app)
        app->disable("off: ReShade overlay callback native fault");
}
}
bool start_reshade(App& a, HMODULE self) {
    HMODULE modules[1024]{}; DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), modules, sizeof modules, &bytes)) return false;
    for (size_t i = 0; i < (std::min)(size_t(bytes / sizeof(HMODULE)), std::size(modules)); ++i) {
        if (!a.startup.pending()) return false;
        const auto module = modules[i];
        const auto reg = reinterpret_cast<bool (*)(HMODULE, uint32_t)>(GetProcAddress(module, "ReShadeRegisterAddon"));
        if (!reg) continue;
        const auto unreg = reinterpret_cast<void (*)(HMODULE)>(GetProcAddress(module, "ReShadeUnregisterAddon"));
        const auto get_table = reinterpret_cast<const imgui_function_table_19191* (*)(uint32_t)>(GetProcAddress(module, "ReShadeGetImGuiFunctionTable"));
        const auto event = reinterpret_cast<void (*)(reshade::addon_event, void*)>(GetProcAddress(module, "ReShadeRegisterEvent"));
        if (!unreg || !get_table || !event || !(table = get_table(IMGUI_VERSION_NUM)) || !reg(self, 17)) {
            a.log("ReShade detected; add-on API 17 / ImGui 19191 unavailable. Using CDAL DX12 hooks."); return false;
        }
        if (!a.startup.pending()) return false;
        a.structured_ui = true;
        event(reshade::addon_event::reshade_overlay, reinterpret_cast<void*>(&callback));
        a.log("ReShade add-on callback registered (API 17, ImGui table 19191); no BSX Present hook.");
        return true;
    }
    return false;
}
}
