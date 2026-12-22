// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "native_ui.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace bsx::overlay {
namespace {
constexpr size_t kMaxPendingActions = 64; // per plugin: a stuck one can't block the others

bool copy_bounded(const char* src, char* dst, size_t cap, bool allow_empty) noexcept {
    if (!dst || !cap) return false;
    std::memset(dst, 0, cap);
    if (!src) return allow_empty;
    const size_t len = std::strlen(src);
    if (len >= cap) return false;
    if (!len && !allow_empty) return false;
    for (size_t i = 0; i < len; ++i) {
        const auto uc = static_cast<unsigned char>(src[i]);
        dst[i] = (uc < 0x20 && uc != '\t') ? ' ' : src[i];
    }
    dst[len] = 0;
    return true;
}

bool parse_items_nul(const char* src, char* dst, size_t cap, int32_t& out_count) noexcept {
    out_count = 0;
    if (!dst || cap < 2) return false;
    std::memset(dst, 0, cap);
    if (!src) return false;
    size_t pos = 0;
    while (pos < cap) {
        if (src[pos] == 0) break;
        size_t len = 0;
        while (pos + len < cap && src[pos + len] != 0) ++len;
        if (pos + len >= cap - 1) return false; // missing room for item NUL + final NUL
        for (size_t i = 0; i < len; ++i) {
            const auto uc = static_cast<unsigned char>(src[pos + i]);
            dst[pos + i] = (uc < 0x20) ? ' ' : src[pos + i];
        }
        dst[pos + len] = 0;
        ++out_count;
        pos += len + 1;
        if (pos >= cap) return false;
        if (src[pos] == 0) {
            dst[pos] = 0;
            return out_count > 0;
        }
    }
    return false;
}

NativeUiStore* store_from(void* context) noexcept {
    return static_cast<NativeUiStore*>(context);
}
} // namespace

NativeUiStore::NativeUiStore() {
    api_.struct_size = sizeof(bsx_overlay_ui_service_v1);
    api_.api_version = 1;
    api_.context = this;
    api_.create_panel = [](void* ctx, const char* owner, const char* title, uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        return s ? s->create_panel(owner, title, out_id, BSX_OVERLAY_CALLER()) : BSX_E_ARGS;
    };
    api_.remove_panel = [](void* ctx, uint64_t pid) -> bsx_result {
        auto* s = store_from(ctx);
        return s ? s->remove_panel(pid) : BSX_E_ARGS;
    };
    api_.clear_panel = [](void* ctx, uint64_t pid) -> bsx_result {
        auto* s = store_from(ctx);
        return s ? s->clear_panel(pid) : BSX_E_ARGS;
    };
    api_.add_text = [](void* ctx, uint64_t pid, const char* text, uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        return s ? s->add_widget(pid, BSX_OVERLAY_UI_TEXT, text ? text : "", nullptr, nullptr,
                                 false, 0.0f, 0.0f, 1.0f, 0, nullptr, nullptr, out_id) : BSX_E_ARGS;
    };
    api_.add_separator = [](void* ctx, uint64_t pid, uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        return s ? s->add_widget(pid, BSX_OVERLAY_UI_SEPARATOR, "", nullptr, nullptr,
                                 false, 0.0f, 0.0f, 1.0f, 0, nullptr, nullptr, out_id) : BSX_E_ARGS;
    };
    api_.add_same_line = [](void* ctx, uint64_t pid, uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        return s ? s->add_widget(pid, BSX_OVERLAY_UI_SAME_LINE, "", nullptr, nullptr,
                                 false, 0.0f, 0.0f, 1.0f, 0, nullptr, nullptr, out_id) : BSX_E_ARGS;
    };
    api_.add_progress = [](void* ctx, uint64_t pid, float fraction, const char* overlay_text,
                           uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        if (!s || !std::isfinite(fraction)) return BSX_E_ARGS;
        const float clamped = (std::max)(0.0f, (std::min)(1.0f, fraction));
        return s->add_widget(pid, BSX_OVERLAY_UI_PROGRESS, "", overlay_text ? overlay_text : "", nullptr,
                             false, clamped, 0.0f, 1.0f, 0, nullptr, nullptr, out_id);
    };
    api_.add_button = [](void* ctx, uint64_t pid, const char* label,
                         bsx_overlay_ui_action_fn cb, void* user, uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        if (!s || !label || !*label) return BSX_E_ARGS;
        return s->add_widget(pid, BSX_OVERLAY_UI_BUTTON, label, nullptr, nullptr,
                             false, 0.0f, 0.0f, 1.0f, 0, cb, user, out_id);
    };
    api_.add_checkbox = [](void* ctx, uint64_t pid, const char* label, uint8_t checked,
                           bsx_overlay_ui_action_fn cb, void* user, uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        if (!s || !label || !*label) return BSX_E_ARGS;
        return s->add_widget(pid, BSX_OVERLAY_UI_CHECKBOX, label, nullptr, nullptr,
                             checked != 0, 0.0f, 0.0f, 1.0f, 0, cb, user, out_id);
    };
    api_.add_slider = [](void* ctx, uint64_t pid, const char* label,
                         float lo, float hi, float init,
                         bsx_overlay_ui_action_fn cb, void* user, uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        if (!s || !label || !*label || !std::isfinite(lo) || !std::isfinite(hi) ||
            !std::isfinite(init) || lo >= hi)
            return BSX_E_ARGS;
        const float clamped = (std::max)(lo, (std::min)(hi, init));
        return s->add_widget(pid, BSX_OVERLAY_UI_SLIDER, label, nullptr, nullptr,
                             false, clamped, lo, hi, 0, cb, user, out_id);
    };
    api_.add_combo = [](void* ctx, uint64_t pid, const char* label, const char* items_nul,
                        int32_t selected, bsx_overlay_ui_action_fn cb, void* user,
                        uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        if (!s || !label || !*label || !items_nul) return BSX_E_ARGS;
        return s->add_widget(pid, BSX_OVERLAY_UI_COMBO, label, nullptr, items_nul,
                             false, 0.0f, 0.0f, 1.0f, selected, cb, user, out_id);
    };
    api_.add_input_text = [](void* ctx, uint64_t pid, const char* label, const char* initial_text,
                             bsx_overlay_ui_action_fn cb, void* user, uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        if (!s || !label || !*label) return BSX_E_ARGS;
        return s->add_widget(pid, BSX_OVERLAY_UI_INPUT_TEXT, label, initial_text ? initial_text : "", nullptr,
                             false, 0.0f, 0.0f, 1.0f, 0, cb, user, out_id);
    };
    api_.add_section = [](void* ctx, uint64_t pid, const char* label, uint8_t default_open,
                          uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        if (!s || !label || !*label) return BSX_E_ARGS;
        return s->add_widget(pid, BSX_OVERLAY_UI_SECTION, label, nullptr, nullptr,
                             default_open != 0, 0.0f, 0.0f, 1.0f, 0, nullptr, nullptr, out_id);
    };
    api_.end_section = [](void* ctx, uint64_t pid, uint64_t* out_id) -> bsx_result {
        auto* s = store_from(ctx);
        return s ? s->add_widget(pid, BSX_OVERLAY_UI_END_SECTION, "", nullptr, nullptr,
                                 false, 0.0f, 0.0f, 1.0f, 0, nullptr, nullptr, out_id) : BSX_E_ARGS;
    };
    api_.set_text = [](void* ctx, uint64_t pid, uint64_t wid, const char* text) -> bsx_result {
        auto* s = store_from(ctx);
        return s ? s->set_text(pid, wid, text) : BSX_E_ARGS;
    };
    api_.set_value = [](void* ctx, uint64_t pid, uint64_t wid,
                        uint8_t bool_value, float float_value, int32_t int_value) -> bsx_result {
        auto* s = store_from(ctx);
        return s ? s->set_value(pid, wid, bool_value, float_value, int_value) : BSX_E_ARGS;
    };
}

void NativeUiStore::set_callback_host(const CallbackHost& host) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    host_ = host;
}

NativeUiStore::PanelRecord* NativeUiStore::find_panel(uint64_t panel_id) {
    for (auto& p : panels_) {
        if (p.panel_id == panel_id) return &p;
    }
    return nullptr;
}

NativeUiStore::WidgetRecord* NativeUiStore::find_widget(PanelRecord& panel, uint64_t widget_id) {
    for (auto& w : panel.widgets) {
        if (w.data.widget_id == widget_id) return &w;
    }
    return nullptr;
}

bsx_result NativeUiStore::create_panel(const char* owner, const char* title, uint64_t* out_panel_id, const void* caller) {
    if (!title || !*title || !out_panel_id) return BSX_E_ARGS;
    PanelRecord rec{};
    const char* safe_owner = (owner && *owner) ? owner : "native";
    if (!copy_bounded(safe_owner, rec.owner, sizeof(rec.owner), false)) return BSX_E_ARGS;
    if (!copy_bounded(title, rec.title, sizeof(rec.title), false)) return BSX_E_ARGS;
    if (host_.owner_of) rec.plugin = host_.owner_of(host_.user, caller);
    std::lock_guard<std::mutex> lock(mutex_);
    if (panels_.size() >= BSX_OVERLAY_UI_MAX_PANELS) return BSX_E_UNAVAILABLE;
    rec.panel_id = next_id_++;
    panels_.push_back(std::move(rec));
    *out_panel_id = panels_.back().panel_id;
    return BSX_OK;
}

bsx_result NativeUiStore::remove_panel(uint64_t panel_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = std::find_if(panels_.begin(), panels_.end(),
                                 [panel_id](const PanelRecord& p) { return p.panel_id == panel_id; });
    if (it == panels_.end()) return BSX_E_NOT_FOUND;
    panels_.erase(it);
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                  [panel_id](const Pending& p) { return p.action.panel_id == panel_id; }),
                   pending_.end());
    return BSX_OK;
}

bsx_result NativeUiStore::clear_panel(uint64_t panel_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* p = find_panel(panel_id);
    if (!p) return BSX_E_NOT_FOUND;
    p->widgets.clear();
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                  [panel_id](const Pending& p) { return p.action.panel_id == panel_id; }),
                   pending_.end());
    return BSX_OK;
}

bsx_result NativeUiStore::add_widget(uint64_t panel_id, uint32_t kind, const char* label,
                                     const char* text_value, const char* items_nul,
                                     bool bool_value, float float_value, float min_value, float max_value,
                                     int32_t int_value, bsx_overlay_ui_action_fn callback, void* user,
                                     uint64_t* out_widget_id) {
    WidgetRecord w{};
    w.data.kind = kind;
    w.data.bool_value = bool_value;
    w.data.float_value = float_value;
    w.data.min_value = min_value;
    w.data.max_value = max_value;
    w.data.int_value = int_value;
    w.callback = callback;
    w.user = user;
    if (!copy_bounded(label ? label : "", w.data.label, sizeof(w.data.label), true)) return BSX_E_ARGS;
    if (!copy_bounded(text_value ? text_value : "", w.data.text_value, sizeof(w.data.text_value), true)) return BSX_E_ARGS;
    if (kind == BSX_OVERLAY_UI_COMBO) {
        if (!parse_items_nul(items_nul, w.data.items_nul, sizeof(w.data.items_nul), w.data.item_count))
            return BSX_E_ARGS;
        if (int_value < 0 || int_value >= w.data.item_count) return BSX_E_ARGS;
        w.data.int_value = int_value;
    }
    if (callback && host_.owner_of) w.plugin = host_.owner_of(host_.user, code_address(callback));

    std::lock_guard<std::mutex> lock(mutex_);
    auto* p = find_panel(panel_id);
    if (!p) return BSX_E_NOT_FOUND;
    if (!w.plugin) w.plugin = p->plugin;
    else if (!p->plugin) p->plugin = w.plugin; // made through a helper outside the plugin's DLL
    if (p->widgets.size() >= BSX_OVERLAY_UI_MAX_WIDGETS) return BSX_E_UNAVAILABLE;
    w.data.widget_id = next_id_++;
    p->widgets.push_back(w);
    if (out_widget_id) *out_widget_id = w.data.widget_id;
    return BSX_OK;
}

bsx_result NativeUiStore::set_text(uint64_t panel_id, uint64_t widget_id, const char* text) {
    if (!text) return BSX_E_ARGS;
    char cleaned[BSX_OVERLAY_UI_MAX_TEXT]{};
    if (!copy_bounded(text, cleaned, sizeof(cleaned), true)) return BSX_E_ARGS;
    std::lock_guard<std::mutex> lock(mutex_);
    auto* p = find_panel(panel_id);
    if (!p) return BSX_E_NOT_FOUND;
    auto* w = find_widget(*p, widget_id);
    if (!w) return BSX_E_NOT_FOUND;
    if (w->data.kind == BSX_OVERLAY_UI_PROGRESS || w->data.kind == BSX_OVERLAY_UI_INPUT_TEXT) {
        std::memcpy(w->data.text_value, cleaned, sizeof(w->data.text_value));
    } else if (w->data.kind == BSX_OVERLAY_UI_TEXT) {
        std::memcpy(w->data.label, cleaned, sizeof(w->data.label));
    } else {
        if (!cleaned[0]) return BSX_E_ARGS;
        std::memcpy(w->data.label, cleaned, sizeof(w->data.label));
    }
    return BSX_OK;
}

bsx_result NativeUiStore::set_value(uint64_t panel_id, uint64_t widget_id, uint8_t bool_value,
                                    float float_value, int32_t int_value) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* p = find_panel(panel_id);
    if (!p) return BSX_E_NOT_FOUND;
    auto* w = find_widget(*p, widget_id);
    if (!w) return BSX_E_NOT_FOUND;
    switch (w->data.kind) {
    case BSX_OVERLAY_UI_CHECKBOX:
    case BSX_OVERLAY_UI_SECTION:
        w->data.bool_value = (bool_value != 0);
        return BSX_OK;
    case BSX_OVERLAY_UI_PROGRESS:
        if (!std::isfinite(float_value)) return BSX_E_ARGS;
        w->data.float_value = (std::max)(0.0f, (std::min)(1.0f, float_value));
        return BSX_OK;
    case BSX_OVERLAY_UI_SLIDER:
        if (!std::isfinite(float_value)) return BSX_E_ARGS;
        w->data.float_value = (std::max)(w->data.min_value, (std::min)(w->data.max_value, float_value));
        return BSX_OK;
    case BSX_OVERLAY_UI_COMBO:
        if (w->data.item_count <= 0) return BSX_E_ARGS;
        w->data.int_value = (std::max)(int32_t{0}, (std::min)(w->data.item_count - 1, int_value));
        return BSX_OK;
    default:
        return BSX_E_ARGS;
    }
}

std::vector<NativeUiPanel> NativeUiStore::snapshot() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<NativeUiPanel> out;
    out.reserve(panels_.size());
    for (const auto& p : panels_) {
        NativeUiPanel np;
        np.panel_id = p.panel_id;
        std::memcpy(np.owner, p.owner, sizeof(np.owner));
        std::memcpy(np.title, p.title, sizeof(np.title));
        np.widgets.reserve(p.widgets.size());
        for (const auto& w : p.widgets) np.widgets.push_back(w.data);
        out.push_back(std::move(np));
    }
    return out;
}

void NativeUiStore::enqueue_action(const NativeUiAction& action) {
    void* plugin = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* p = find_panel(action.panel_id);
        auto* w = p ? find_widget(*p, action.widget_id) : nullptr;
        if (!w) return;
        plugin = w->plugin;
        const auto queued = std::count_if(pending_.begin(), pending_.end(),
                                          [plugin](const Pending& q) { return q.plugin == plugin; });
        // A full queue drops the new action but still asks again: the calls that fill it may be
        // waiting for a request that was refused.
        if (static_cast<size_t>(queued) < kMaxPendingActions) {
            if (w->data.kind == BSX_OVERLAY_UI_CHECKBOX) w->data.bool_value = action.bool_value;
            else if (w->data.kind == BSX_OVERLAY_UI_SLIDER) w->data.float_value = action.float_value;
            else if (w->data.kind == BSX_OVERLAY_UI_COMBO && w->data.item_count > 0)
                w->data.int_value = (std::max)(int32_t{0}, (std::min)(w->data.item_count - 1, action.int_value));
            else if (w->data.kind == BSX_OVERLAY_UI_INPUT_TEXT)
                (void)copy_bounded(action.text_value.c_str(), w->data.text_value, sizeof(w->data.text_value), true);
            pending_.push_back({action, plugin});
        }
    }
    requests_.ask(host_, {plugin});
}

bool NativeUiStore::has_pending() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !pending_.empty();
}

void NativeUiStore::request_dispatch() {
    std::vector<void*> plugins;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& q : pending_)
            if (std::find(plugins.begin(), plugins.end(), q.plugin) == plugins.end()) plugins.push_back(q.plugin);
    }
    requests_.ask(host_, plugins);
}

int NativeUiStore::remove_plugin(void* plugin) {
    if (!plugin) return 0;
    int removed = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = panels_.begin(); it != panels_.end();) {
            if (it->plugin == plugin) { it = panels_.erase(it); ++removed; continue; }
            for (auto& w : it->widgets) if (w.plugin == plugin) { w.callback = nullptr; w.plugin = nullptr; }
            ++it;
        }
        pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                      [plugin](const Pending& q) { return q.plugin == plugin; }),
                       pending_.end());
    }
    requests_.done(plugin);
    return removed;
}

void NativeUiStore::dispatch_pending() {
    requests_.all_done(); // also of owners whose calls were removed meanwhile
    std::vector<void*> plugins;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& q : pending_)
            if (std::find(plugins.begin(), plugins.end(), q.plugin) == plugins.end()) plugins.push_back(q.plugin);
    }
    for (void* plugin : plugins) dispatch_pending(plugin);
}

void NativeUiStore::dispatch_pending(void* plugin) {
    requests_.done(plugin);
    std::vector<NativeUiAction> batch;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<Pending> rest;
        for (auto& q : pending_) {
            if (q.plugin == plugin) batch.push_back(std::move(q.action));
            else rest.push_back(std::move(q));
        }
        pending_.swap(rest);
    }
    struct Call {
        const NativeUiAction& act;
        bsx_overlay_ui_action_fn cb = nullptr;
        void* user = nullptr;
        std::string text;
        void run() {
            cb(act.panel_id, act.widget_id, act.kind, act.bool_value ? 1 : 0,
               act.float_value, act.int_value, text.c_str(), user);
        }
    };
    for (const auto& act : batch) {
        Call call{act, nullptr, nullptr, act.text_value};
        char owner[BSX_OVERLAY_UI_MAX_TEXT]{};
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto* p = find_panel(act.panel_id);
            if (!p) continue;
            auto* w = find_widget(*p, act.widget_id);
            if (!w || w->data.kind != act.kind) continue;
            std::memcpy(owner, p->owner, sizeof(owner));
            call.cb = w->callback;
            call.user = w->user;
            if (act.kind == BSX_OVERLAY_UI_COMBO) {
                int32_t idx = 0;
                const char* cur = w->data.items_nul;
                while (cur < w->data.items_nul + BSX_OVERLAY_UI_MAX_ITEMS && *cur) {
                    if (idx == act.int_value) { call.text = cur; break; }
                    cur += std::strlen(cur) + 1;
                    ++idx;
                }
            }
        }
        if (!call.cb) continue;
        if (plugin || !host_.guard) {
            // The loader is running this as the plugin's own deferred call. Let a fault or
            // exception reach it: it names that plugin and switches it off.
            call.run();
            continue;
        }
        if (host_.guard(host_.user, owner, [](void* c) { static_cast<Call*>(c)->run(); }, &call)) continue;
        // It broke once and nobody can switch the .asi off: keep its panel, stop calling it.
        std::lock_guard<std::mutex> lock(mutex_);
        if (auto* p = find_panel(act.panel_id)) for (auto& w : p->widgets) if (!w.plugin) w.callback = nullptr;
    }
}
} // namespace bsx::overlay
