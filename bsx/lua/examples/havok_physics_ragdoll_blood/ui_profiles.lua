-- Tab 6: Profiles panel and profile view-controller for havok_physics_ragdoll_blood.
-- Supports create, load, live fine-tune/save in place, revert, rename, duplicate,
-- permanent deletion (including seeded defaults), startup auto-load, and JSON export/import.

local M = {}

local function log_prof(msg)
    if bsx and bsx.log then
        pcall(bsx.log, "havok_physics_ragdoll_blood [profiles]: " .. tostring(msg))
    end
end

function M.attach_controller(ctx)
    local profiles = ctx.profiles
    local cfg = ctx.cfg
    local w = ctx.w
    local prof_ui = ctx.prof_ui

    local function set_feedback(msg, show_in_tabs)
        prof_ui.feedback = msg
        if w.p6_action and ctx.panels.p6 then
            ctx.panels.p6:set_text(w.p6_action, ctx.clip_str(msg, 124))
        end
        if show_in_tabs ~= false then
            ctx.refresh_status(msg)
        end
    end
    ctx.set_profile_feedback = set_feedback

    local function build_listbox_items()
        local plist = profiles.list()
        if #plist == 0 then
            prof_ui.selected_id = nil
            return { "(No profiles saved)" }, {}, 0
        end
        local active_id = profiles.get_active_id()
        local startup_id = profiles.get_startup_id()
        local dirty = profiles.is_modified(cfg)
        local labels, ids = {}, {}
        local sel_idx = 0
        for i = 1, #plist do
            local p = plist[i]
            local lbl = p.name
            if p.id == active_id then
                lbl = lbl .. (dirty and " [Active*]" or " [Active]")
            end
            if p.id == startup_id then
                lbl = lbl .. " [Startup]"
            end
            labels[i] = ctx.clip_str(lbl, 118)
            ids[i] = p.id
            if p.id == prof_ui.selected_id then
                sel_idx = i
            end
        end
        if sel_idx == 0 then
            sel_idx = 1
            prof_ui.selected_id = ids[1]
        end
        return labels, ids, sel_idx
    end
    ctx.build_listbox_items = build_listbox_items

    local function update_status_labels()
        local active_id = profiles.get_active_id()
        local active_p = active_id and profiles.get(active_id) or nil
        local startup_id = profiles.get_startup_id()
        local startup_p = startup_id and profiles.get(startup_id) or nil
        local dirty = profiles.is_modified(cfg)

        local active_str
        if active_p then
            active_str = active_p.name .. (dirty and " (modified)" or " (saved)")
        else
            active_str = "None (unsaved)"
        end

        if w.s6 and ctx.panels.p6 then
            local s6_msg = string.format("Active: %s | Startup: %s | %d saved",
                active_str,
                startup_p and startup_p.name or "None",
                profiles.count())
            ctx.panels.p6:set_text(w.s6, ctx.clip_str(s6_msg, 124))
        end

        if w.p6_action and ctx.panels.p6 and prof_ui.feedback then
            ctx.panels.p6:set_text(w.p6_action, ctx.clip_str(prof_ui.feedback, 124))
        end

        if dirty ~= prof_ui.last_dirty then
            prof_ui.last_dirty = dirty
            if ctx.panels.p6 and w.p6_list then
                local lb_labels, lb_ids, lb_sel = build_listbox_items()
                prof_ui.list_ids = lb_ids
                ctx.panels.p6:set_items(w.p6_list, lb_labels, lb_sel)
            end
        end
    end
    ctx.update_profile_status_labels = update_status_labels

    local function sync_profile_views(fill_inputs)
        prof_ui.last_dirty = profiles.is_modified(cfg)
        if ctx.panels.p6 and w.p6_list then
            local lb_labels, lb_ids, lb_sel = build_listbox_items()
            prof_ui.list_ids = lb_ids
            ctx.panels.p6:set_items(w.p6_list, lb_labels, lb_sel)
        end
        if fill_inputs and ctx.panels.p6 then
            local p = prof_ui.selected_id and profiles.get(prof_ui.selected_id) or nil
            prof_ui.name_buf = p and p.name or ""
            prof_ui.notes_buf = p and (p.notes or "") or ""
            if w.p6_name then ctx.panels.p6:set_value(w.p6_name, prof_ui.name_buf) end
            if w.p6_notes then ctx.panels.p6:set_value(w.p6_notes, prof_ui.notes_buf) end
        end
        update_status_labels()
    end
    ctx.sync_profile_views = sync_profile_views

    ctx.load_profile_by_id = function(id)
        local p, err = profiles.load_profile(id, cfg)
        if not p then
            set_feedback("Load failed: " .. tostring(err))
            return false
        end
        cfg.mod_enabled = true
        prof_ui.selected_id = p.id
        ctx.apply_all()
        ctx.sync_widgets()
        sync_profile_views(true)
        log_prof("loaded '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback("Loaded '" .. p.name .. "'")
        return true
    end

    ctx.save_active_profile = function()
        local active_id = profiles.get_active_id()
        if not active_id then
            set_feedback("No active profile: load one or click Create New first")
            return false
        end
        local notes_opt = (prof_ui.selected_id == active_id) and prof_ui.notes_buf or nil
        local p, err = profiles.save_profile(active_id, cfg, notes_opt)
        if not p then
            set_feedback("Save failed: " .. tostring(err))
            return false
        end
        sync_profile_views(false)
        log_prof("saved changes to '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback("Saved changes to '" .. p.name .. "'")
        return true
    end

    ctx.revert_active_profile = function()
        local active_id = profiles.get_active_id()
        if not active_id then
            set_feedback("No active profile to revert")
            return false
        end
        local p, err = profiles.load_profile(active_id, cfg)
        if not p then
            set_feedback("Revert failed: " .. tostring(err))
            return false
        end
        cfg.mod_enabled = true
        ctx.apply_all()
        ctx.sync_widgets()
        sync_profile_views(true)
        log_prof("reverted '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback("Reverted '" .. p.name .. "' to saved settings")
        return true
    end

    ctx.save_over_selected_profile = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback("Select a profile first (or click Create New)")
            return false
        end
        local p, err = profiles.save_profile(id, cfg, prof_ui.notes_buf)
        if not p then
            set_feedback("Save Over failed: " .. tostring(err))
            return false
        end
        sync_profile_views(false)
        log_prof("saved over '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback("Saved live settings over '" .. p.name .. "'")
        return true
    end

    ctx.create_new_profile = function()
        local p, err = profiles.create_profile(prof_ui.name_buf, cfg, prof_ui.notes_buf)
        if not p then
            set_feedback("Create failed: " .. tostring(err))
            return false
        end
        prof_ui.selected_id = p.id
        sync_profile_views(true)
        log_prof("created '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback("Created profile '" .. p.name .. "'")
        return true
    end

    ctx.rename_selected_profile = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback("No profile selected to rename")
            return false
        end
        local p, err = profiles.rename_profile(id, prof_ui.name_buf, prof_ui.notes_buf)
        if not p then
            set_feedback("Rename failed: " .. tostring(err))
            return false
        end
        sync_profile_views(true)
        log_prof("renamed " .. p.id .. " to '" .. p.name .. "'")
        set_feedback("Renamed profile to '" .. p.name .. "'")
        return true
    end

    ctx.duplicate_selected_profile = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback("No profile selected to duplicate")
            return false
        end
        local p, err = profiles.duplicate_profile(id)
        if not p then
            set_feedback("Duplicate failed: " .. tostring(err))
            return false
        end
        prof_ui.selected_id = p.id
        sync_profile_views(true)
        log_prof("duplicated " .. id .. " as '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback("Duplicated as '" .. p.name .. "'")
        return true
    end

    ctx.delete_selected_profile = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback("No profile selected to delete")
            return false
        end
        -- Pick neighbor before deletion so cursor stays near deleted row.
        local plist = profiles.list()
        local next_id = nil
        for i = 1, #plist do
            if plist[i].id == id then
                if plist[i + 1] then
                    next_id = plist[i + 1].id
                elseif plist[i - 1] then
                    next_id = plist[i - 1].id
                end
                break
            end
        end
        local ok, deleted_name = profiles.delete_profile(id)
        if not ok then
            set_feedback("Delete failed: " .. tostring(deleted_name))
            return false
        end
        prof_ui.selected_id = next_id
        sync_profile_views(true)
        log_prof("deleted '" .. tostring(deleted_name) .. "' (" .. id .. ")")
        set_feedback("Deleted '" .. tostring(deleted_name) .. "' permanently")
        return true
    end

    ctx.set_selected_startup = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback("Select a profile to set as Startup")
            return false
        end
        local ok, name_or_err = profiles.set_startup(id)
        if not ok then
            set_feedback("Startup set failed: " .. tostring(name_or_err))
            return false
        end
        sync_profile_views(false)
        log_prof("startup profile set to '" .. tostring(name_or_err) .. "' (" .. id .. ")")
        set_feedback("Startup profile set to '" .. tostring(name_or_err) .. "'")
        return true
    end

    ctx.clear_startup_profile = function()
        profiles.set_startup(nil)
        sync_profile_views(false)
        log_prof("startup profile cleared")
        set_feedback("Cleared startup auto-load profile")
        return true
    end

    ctx.restore_default_profiles = function()
        local n = profiles.restore_defaults()
        if not prof_ui.selected_id then
            local plist = profiles.list()
            if #plist > 0 then prof_ui.selected_id = plist[1].id end
        end
        sync_profile_views(true)
        if n > 0 then
            log_prof("restored " .. tostring(n) .. " default profile(s)")
            set_feedback(string.format("Restored %d default profile(s)", n))
        else
            set_feedback("All built-in defaults already exist (click Refresh Built-ins to update them)")
        end
        return n
    end

    ctx.refresh_builtin_profiles = function()
        local n = profiles.refresh_builtins()
        local active_id = profiles.get_active_id()
        local active_p = active_id and profiles.get(active_id) or nil
        if n > 0 and active_p and active_p.builtin_id then
            profiles.load_profile(active_id, cfg)
            cfg.mod_enabled = true
            ctx.apply_all()
            ctx.sync_widgets()
        end
        sync_profile_views(true)
        if n > 0 then
            log_prof("refreshed " .. tostring(n) .. " built-in profile(s)")
            set_feedback(string.format("Refreshed %d built-in profile(s) to latest defaults", n))
        else
            set_feedback("No built-in profiles present (click Restore Defaults first)")
        end
        return n
    end

    ctx.export_selected_to_file = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback("Select a profile to export")
            return false
        end
        local rel_path, json_text, err = profiles.export_to_file(id)
        if err then
            set_feedback(err)
            return false
        end
        local clip_sfx = ""
        if json_text and bsx.system and bsx.system.copy_text then
            local ok_call, ok_cp = pcall(bsx.system.copy_text, json_text)
            if ok_call and ok_cp then clip_sfx = " (+ clipboard)" end
        end
        log_prof("exported " .. id .. " -> " .. tostring(rel_path))
        set_feedback("Exported " .. tostring(rel_path) .. clip_sfx)
        return true
    end

    ctx.copy_selected_json = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback("Select a profile to copy")
            return false
        end
        if not bsx.system or not bsx.system.copy_text then
            set_feedback("Clipboard API unavailable")
            return false
        end
        local json_text, err = profiles.export_to_json(id)
        if not json_text then
            set_feedback("Export failed: " .. tostring(err))
            return false
        end
        local ok_call, ok_cp, cp_err = pcall(bsx.system.copy_text, json_text)
        if not ok_call or not ok_cp then
            set_feedback("Clipboard copy failed: " .. tostring(ok_call and cp_err or ok_cp))
            return false
        end
        local p = profiles.get(id)
        set_feedback("Copied JSON for '" .. (p and p.name or id) .. "' to clipboard")
        return true
    end

    ctx.import_from_clipboard = function()
        if not bsx.system or not bsx.system.paste_text then
            set_feedback("Clipboard API unavailable")
            return false
        end
        local ok_call, raw, paste_err = pcall(bsx.system.paste_text)
        if not ok_call or not raw then
            set_feedback("Clipboard read failed: " .. tostring(ok_call and paste_err or raw))
            return false
        end
        local p, err = profiles.import_from_json(raw, "Clipboard Profile")
        if not p then
            set_feedback("Import failed: " .. tostring(err))
            return false
        end
        prof_ui.selected_id = p.id
        sync_profile_views(true)
        log_prof("imported from clipboard -> '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback("Imported '" .. p.name .. "' (click Load Selected to apply)")
        return true
    end

    ctx.import_from_folder = function()
        local imported, skipped, err = profiles.import_from_folder()
        if err then
            set_feedback("Import Folder: " .. tostring(err))
            return false
        end
        if #imported > 0 then
            prof_ui.selected_id = imported[#imported].id
            sync_profile_views(true)
        end
        local msg = string.format("Imported %d profile(s) from data/imports/", #imported)
        if skipped > 0 then
            msg = msg .. string.format(" (%d skipped)", skipped)
        end
        log_prof(msg)
        set_feedback(msg)
        return #imported > 0
    end
end

function M.build(ctx)
    local w = ctx.w
    local prof_ui = ctx.prof_ui

    local p6 = bsx.ui.panel("Profiles", {
        title = "Profiles",
        width = 480,
    })
    ctx.panels.p6 = p6

    w.s6 = p6:text("Profiles ready")
    w.p6_action = p6:text(ctx.clip_str(prof_ui.feedback or "Profiles ready", 124))
    w.p6_autoload = p6:checkbox("Auto-Load on Click", prof_ui.auto_load_on_click ~= false, function(v)
        prof_ui.auto_load_on_click = (v == true)
        if prof_ui.auto_load_on_click then
            ctx.set_profile_feedback("Auto-Load ON: clicking a profile loads it immediately", false)
        else
            ctx.set_profile_feedback("Auto-Load OFF: click a profile to browse, then Load Selected", false)
        end
    end)
    p6:tooltip("ON: clicking any profile in the list immediately loads it across Tabs 1-4.\nOFF: select first, then click Load Selected.")

    p6:section("Saved Profiles")
    local labels, ids, sel_idx = ctx.build_listbox_items()
    prof_ui.list_ids = ids
    w.p6_list = p6:listbox("Profiles", labels, {
        height = 200,
        searchable = true,
        selected = sel_idx,
    }, function(idx)
        local id = prof_ui.list_ids[idx]
        if not id then return end
        local prev_sel = prof_ui.selected_id
        prof_ui.selected_id = id
        if prof_ui.auto_load_on_click ~= false then
            if ctx.profiles.get_active_id() == id and not ctx.profiles.is_modified(ctx.cfg) then
                if prev_sel ~= id then
                    ctx.sync_profile_views(true)
                end
                return
            end
            ctx.load_profile_by_id(id)
            return
        end
        local p = ctx.profiles.get(id)
        if p then
            prof_ui.name_buf = p.name
            prof_ui.notes_buf = p.notes or ""
            if w.p6_name then p6:set_value(w.p6_name, prof_ui.name_buf) end
            if w.p6_notes then p6:set_value(w.p6_notes, prof_ui.notes_buf) end
            local base = "Selected '" .. p.name .. "' (NOT loaded yet: click Load Selected)"
            if p.notes and #p.notes > 0 then
                prof_ui.feedback = base .. " | Notes: " .. p.notes
            else
                prof_ui.feedback = base
            end
        end
        ctx.sync_profile_views(false)
    end)
    p6:tooltip("Click a profile to load (Auto-Load ON) or select (OFF). [Active] = loaded, * = modified, [Startup] = auto-load.")

    p6:button("Load Selected", function()
        if not prof_ui.selected_id then
            ctx.set_profile_feedback("No profile selected to load")
            return
        end
        ctx.load_profile_by_id(prof_ui.selected_id)
    end)
    p6:tooltip("Applies the highlighted profile across Tabs 1-4 and tracks it as Active.")
    p6:same_line()
    p6:button("Save Changes", function()
        ctx.save_active_profile()
    end)
    p6:tooltip("Overwrites the Active profile in place with live sliders, keeping its ID, order, and Startup flag.")
    p6:same_line()
    p6:button("Revert Active", function()
        ctx.revert_active_profile()
    end)
    p6:tooltip("Discards unsaved tweaks by reloading the saved version of the Active profile.")

    local init_p = prof_ui.selected_id and ctx.profiles.get(prof_ui.selected_id) or nil
    prof_ui.name_buf = init_p and init_p.name or ""
    prof_ui.notes_buf = init_p and (init_p.notes or "") or ""

    w.p6_name = p6:input_text("Profile Name", prof_ui.name_buf, function(txt)
        prof_ui.name_buf = txt or ""
    end, { live = true })
    p6:tooltip("Name used by Create New and Rename Selected (up to 48 characters).")

    w.p6_notes = p6:input_text("Notes", prof_ui.notes_buf, function(txt)
        prof_ui.notes_buf = txt or ""
    end, { live = true })
    p6:tooltip("Optional description saved on Create New, Save Changes, Save Over, or Rename.")

    p6:section("Create, Overwrite & Reset")
    p6:button("Save Over Selected", function()
        ctx.save_over_selected_profile()
    end)
    p6:tooltip("Overwrites the highlighted profile with current live settings and Notes, keeping its name and ID.")
    p6:same_line()
    p6:button("Create New", function()
        ctx.create_new_profile()
    end)
    p6:tooltip("Saves current live sliders and toggles as a new profile using Profile Name and Notes above.")
    p6:same_line()
    p6:button("Reset All Vanilla", function()
        ctx.reset_all_vanilla()
    end)
    p6:tooltip("Stops vortex and restores every slider and toggle across all tabs back to native game values.")

    p6:section("Organize & Startup")
    p6:button("Rename Selected", function()
        ctx.rename_selected_profile()
    end)
    p6:tooltip("Renames the highlighted profile to Profile Name (and saves Notes), preserving its ID and Startup flag.")
    p6:same_line()
    p6:button("Duplicate", function()
        ctx.duplicate_selected_profile()
    end)
    p6:tooltip("Creates an independent copy of the highlighted profile so you can iterate safely.")
    p6:same_line()
    p6:button("Delete Selected", function()
        ctx.delete_selected_profile()
    end)
    p6:tooltip("Permanently removes the highlighted profile (including defaults); deleted defaults do not return.")

    p6:button("Set as Startup", function()
        ctx.set_selected_startup()
    end)
    p6:tooltip("Marks the highlighted profile to auto-load whenever Havok Physics, Ragdoll & Blood Control starts.")
    p6:same_line()
    p6:button("Clear Startup", function()
        ctx.clear_startup_profile()
    end)
    p6:tooltip("Disables startup auto-load so no profile loads automatically on launch.")

    p6:button("Restore Defaults", function()
        ctx.restore_default_profiles()
    end)
    p6:tooltip("Re-adds any deleted built-in default profiles without overwriting existing or custom profiles.")
    p6:same_line()
    p6:button("Refresh Built-ins", function()
        ctx.refresh_builtin_profiles()
    end)
    p6:tooltip("Resets present built-in profiles to latest stock defaults without touching custom profiles.")

    p6:section("Export & Import (Share Profiles)")
    p6:button("Export File (.json)", function()
        ctx.export_selected_to_file()
    end)
    p6:tooltip("Writes the highlighted profile to data/exports/<slug>.json and copies its JSON to the clipboard.")
    p6:same_line()
    p6:button("Copy JSON", function()
        ctx.copy_selected_json()
    end)
    p6:tooltip("Copies the highlighted profile's JSON directly to the Windows clipboard for quick sharing.")

    p6:button("Import Clipboard", function()
        ctx.import_from_clipboard()
    end)
    p6:tooltip("Reads profile JSON from the Windows clipboard, validates every slider, and saves it as a new profile.")
    p6:same_line()
    p6:button("Import Folder", function()
        ctx.import_from_folder()
    end)
    p6:tooltip("Imports all valid .json files placed in this script's data/imports/ folder.")

    ctx.update_profile_status_labels()
end

function M.sync(ctx)
    local p6 = ctx.panels.p6
    if not p6 then return end
    if ctx.w.p6_autoload then
        p6:set_value(ctx.w.p6_autoload, ctx.prof_ui.auto_load_on_click ~= false)
    end
    ctx.update_profile_status_labels()
end

return M
