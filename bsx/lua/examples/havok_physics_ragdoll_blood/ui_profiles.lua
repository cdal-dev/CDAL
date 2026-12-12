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
    local T = ctx.T
    local prof_ui = ctx.prof_ui

    local function render_profile_feedback()
        if prof_ui.feedback_spec then
            prof_ui.feedback = ctx.render_spec(prof_ui.feedback_spec)
        end
    end
    ctx.render_profile_feedback = render_profile_feedback

    local function set_feedback(msg_or_spec, show_in_tabs)
        local msg
        if type(msg_or_spec) == "table" and msg_or_spec.key then
            prof_ui.feedback_spec = msg_or_spec
            msg = ctx.render_spec(msg_or_spec)
        else
            prof_ui.feedback_spec = nil
            msg = tostring(msg_or_spec or "")
        end
        prof_ui.feedback = msg
        ctx.set_text_cached(ctx.panels.p6, w.p6_action, ctx.clip_str(msg, 240))
        if show_in_tabs ~= false then
            ctx.refresh_status(msg_or_spec)
        end
    end
    ctx.set_profile_feedback = set_feedback

    local function build_listbox_items()
        local plist = profiles.list()
        if #plist == 0 then
            prof_ui.selected_id = nil
            return { T("p.none_sv") }, {}, 0
        end
        local active_id = profiles.get_active_id()
        local startup_id = profiles.get_startup_id()
        local dirty = profiles.is_modified(cfg)
        local labels, ids = {}, {}
        local sel_idx = 0
        for i = 1, #plist do
            local p = plist[i]
            local lbl = ctx.profile_display_name(p)
            if p.id == active_id then
                lbl = lbl .. (dirty and T("p.tag_am") or T("p.tag_a"))
            end
            if p.id == startup_id then
                lbl = lbl .. T("p.tag_s")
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
            local aname = ctx.profile_display_name(active_p)
            if prof_ui.apply_error then
                active_str = T("m.act_err", { label = aname, err = prof_ui.apply_error })
            else
                active_str = dirty and T("p.mod", { name = aname }) or T("p.svd", { name = aname })
            end
        else
            active_str = T("p.none_u")
        end

        if w.s6 and ctx.panels.p6 then
            local s6_msg = T("p.s6", {
                act = active_str,
                st = startup_p and ctx.profile_display_name(startup_p) or T("p.none"),
                n = profiles.count(),
            })
            ctx.set_text_cached(ctx.panels.p6, w.s6, ctx.clip_str(s6_msg, 240))
        end

        if w.p6_action and ctx.panels.p6 and prof_ui.feedback then
            ctx.set_text_cached(ctx.panels.p6, w.p6_action, ctx.clip_str(prof_ui.feedback, 240))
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
            prof_ui.name_buf = p and ctx.profile_display_name(p) or ""
            prof_ui.notes_buf = p and ctx.profile_display_notes(p) or ""
            prof_ui.user_edited_inputs = false
            if w.p6_name then ctx.panels.p6:set_value(w.p6_name, prof_ui.name_buf) end
            if w.p6_notes then ctx.panels.p6:set_value(w.p6_notes, prof_ui.notes_buf) end
        end
        update_status_labels()
    end
    ctx.sync_profile_views = sync_profile_views

    ctx.load_profile_by_id = function(id)
        local p, err = profiles.load_profile(id, cfg)
        if not p then
            set_feedback({ key = "p.ld_e", vars = { err = tostring(err) } })
            return false
        end
        cfg.mod_enabled = true
        prof_ui.selected_id = p.id
        local ok, apply_err = ctx.apply_all()
        ctx.sync_widgets()
        sync_profile_views(true)
        if not ok then
            set_feedback({ key = "p.ld_e", vars = { err = tostring(apply_err) } })
            return false
        end
        log_prof("loaded '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback({ key = "p.ld_ok", vars = { name = { _pid = p.id, _fb = p.name } } })
        return true
    end

    ctx.save_active_profile = function()
        local active_id = profiles.get_active_id()
        if not active_id then
            set_feedback({ key = "p.no_act" })
            return false
        end
        local notes_opt = (prof_ui.selected_id == active_id) and prof_ui.notes_buf or nil
        local p, err = profiles.save_profile(active_id, cfg, notes_opt)
        if not p then
            set_feedback({ key = "p.sv_e", vars = { err = tostring(err) } })
            return false
        end
        sync_profile_views(false)
        log_prof("saved changes to '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback({ key = "p.sv_ok", vars = { name = { _pid = p.id, _fb = p.name } } })
        return true
    end

    ctx.revert_active_profile = function()
        local active_id = profiles.get_active_id()
        if not active_id then
            set_feedback({ key = "p.no_rv" })
            return false
        end
        local p, err = profiles.load_profile(active_id, cfg)
        if not p then
            set_feedback({ key = "p.rv_e", vars = { err = tostring(err) } })
            return false
        end
        cfg.mod_enabled = true
        local ok, apply_err = ctx.apply_all()
        ctx.sync_widgets()
        sync_profile_views(true)
        if not ok then
            set_feedback({ key = "p.rv_e", vars = { err = tostring(apply_err) } })
            return false
        end
        log_prof("reverted '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback({ key = "p.rv_ok", vars = { name = { _pid = p.id, _fb = p.name } } })
        return true
    end

    ctx.save_over_selected_profile = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback({ key = "p.sel_so" })
            return false
        end
        local p, err = profiles.save_profile(id, cfg, prof_ui.notes_buf)
        if not p then
            set_feedback({ key = "p.so_e", vars = { err = tostring(err) } })
            return false
        end
        sync_profile_views(false)
        log_prof("saved over '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback({ key = "p.so_ok", vars = { name = { _pid = p.id, _fb = p.name } } })
        return true
    end

    ctx.create_new_profile = function()
        local p, err = profiles.create_profile(prof_ui.name_buf, cfg, prof_ui.notes_buf)
        if not p then
            set_feedback({ key = "p.cr_e", vars = { err = tostring(err) } })
            return false
        end
        prof_ui.selected_id = p.id
        sync_profile_views(true)
        log_prof("created '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback({ key = "p.cr_ok", vars = { name = p.name } })
        return true
    end

    ctx.rename_selected_profile = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback({ key = "p.no_rn" })
            return false
        end
        local p, err = profiles.rename_profile(id, prof_ui.name_buf, prof_ui.notes_buf)
        if not p then
            set_feedback({ key = "p.rn_e", vars = { err = tostring(err) } })
            return false
        end
        sync_profile_views(true)
        log_prof("renamed " .. p.id .. " to '" .. p.name .. "'")
        set_feedback({ key = "p.rn_ok", vars = { name = p.name } })
        return true
    end

    ctx.duplicate_selected_profile = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback({ key = "p.no_dp" })
            return false
        end
        local p, err = profiles.duplicate_profile(id)
        if not p then
            set_feedback({ key = "p.dp_e", vars = { err = tostring(err) } })
            return false
        end
        prof_ui.selected_id = p.id
        sync_profile_views(true)
        log_prof("duplicated " .. id .. " as '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback({ key = "p.dp_ok", vars = { name = p.name } })
        return true
    end

    ctx.delete_selected_profile = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback({ key = "p.no_dl" })
            return false
        end
        -- Pick neighbor before deletion so cursor stays near deleted row.
        local plist = profiles.list()
        local next_id = nil
        local del_p = profiles.get(id)
        local del_disp = del_p and ctx.profile_display_name(del_p) or nil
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
            set_feedback({ key = "p.dl_e", vars = { err = tostring(deleted_name) } })
            return false
        end
        prof_ui.selected_id = next_id
        sync_profile_views(true)
        log_prof("deleted '" .. tostring(deleted_name) .. "' (" .. id .. ")")
        set_feedback({ key = "p.dl_ok", vars = { name = tostring(del_disp or deleted_name) } })
        return true
    end

    ctx.set_selected_startup = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback({ key = "p.sel_st" })
            return false
        end
        local ok, name_or_err = profiles.set_startup(id)
        if not ok then
            set_feedback({ key = "p.st_e", vars = { err = tostring(name_or_err) } })
            return false
        end
        sync_profile_views(false)
        log_prof("startup profile set to '" .. tostring(name_or_err) .. "' (" .. id .. ")")
        set_feedback({ key = "p.st_ok", vars = { name = { _pid = id, _fb = tostring(name_or_err) } } })
        return true
    end

    ctx.clear_startup_profile = function()
        local ok, err = profiles.set_startup(nil)
        if not ok then
            set_feedback({ key = "p.st_e", vars = { err = tostring(err) } })
            return false
        end
        sync_profile_views(false)
        log_prof("startup profile cleared")
        set_feedback({ key = "p.st_cl" })
        return true
    end

    ctx.restore_default_profiles = function()
        local n, err = profiles.restore_defaults()
        if not prof_ui.selected_id then
            local plist = profiles.list()
            if #plist > 0 then prof_ui.selected_id = plist[1].id end
        end
        sync_profile_views(true)
        if err then
            set_feedback({ key = "p.sv_e", vars = { err = tostring(err) } })
        elseif n > 0 then
            log_prof("restored " .. tostring(n) .. " default profile(s)")
            set_feedback({ key = "p.rs_ok", vars = { n = n } })
        else
            set_feedback({ key = "p.rs_al" })
        end
        return n
    end

    ctx.refresh_builtin_profiles = function()
        local n, write_err = profiles.refresh_builtins()
        if write_err then
            sync_profile_views(false)
            set_feedback({ key = "p.sv_e", vars = { err = tostring(write_err) } })
            return n
        end
        local active_id = profiles.get_active_id()
        local active_p = active_id and profiles.get(active_id) or nil
        if n > 0 and active_p and active_p.builtin_id then
            profiles.load_profile(active_id, cfg)
            cfg.mod_enabled = true
            local ok, err = ctx.apply_all()
            ctx.sync_widgets()
            if not ok then
                sync_profile_views(true)
                set_feedback({ key = "p.ld_e", vars = { err = tostring(err) } })
                return n
            end
        end
        sync_profile_views(true)
        if n > 0 then
            log_prof("refreshed " .. tostring(n) .. " built-in profile(s)")
            set_feedback({ key = "p.rf_ok", vars = { n = n } })
        else
            set_feedback({ key = "p.rf_no" })
        end
        return n
    end

    ctx.export_selected_to_file = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback({ key = "p.sel_ex" })
            return false
        end
        local rel_path, json_text, err = profiles.export_to_file(id)
        if err then
            set_feedback(err)
            return false
        end
        local clip_var = ""
        if json_text and bsx.system and bsx.system.copy_text then
            local ok_call, ok_cp = pcall(bsx.system.copy_text, json_text)
            if ok_call and ok_cp then clip_var = { _key = "p.cp_sfx" } end
        end
        log_prof("exported " .. id .. " -> " .. tostring(rel_path))
        set_feedback({ key = "p.ex_ok", vars = { path = tostring(rel_path), clip = clip_var } })
        return true
    end

    ctx.copy_selected_json = function()
        local id = prof_ui.selected_id
        if not id then
            set_feedback({ key = "p.sel_cp" })
            return false
        end
        if not bsx.system or not bsx.system.copy_text then
            set_feedback({ key = "p.no_cb" })
            return false
        end
        local json_text, err = profiles.export_to_json(id)
        if not json_text then
            set_feedback({ key = "p.ex_e", vars = { err = tostring(err) } })
            return false
        end
        local ok_call, ok_cp, cp_err = pcall(bsx.system.copy_text, json_text)
        if not ok_call or not ok_cp then
            set_feedback({ key = "p.cb_e", vars = { err = tostring(ok_call and cp_err or ok_cp) } })
            return false
        end
        local p = profiles.get(id)
        set_feedback({ key = "p.cp_ok", vars = { name = p and { _pid = p.id, _fb = p.name } or id } })
        return true
    end

    ctx.import_from_clipboard = function()
        if not bsx.system or not bsx.system.paste_text then
            set_feedback({ key = "p.no_cb" })
            return false
        end
        local ok_call, raw, paste_err = pcall(bsx.system.paste_text)
        if not ok_call or not raw then
            set_feedback({ key = "p.cr_rd", vars = { err = tostring(ok_call and paste_err or raw) } })
            return false
        end
        local p, err = profiles.import_from_json(raw, T("pe.clip_def"))
        if not p then
            set_feedback({ key = "p.im_e", vars = { err = tostring(err) } })
            return false
        end
        prof_ui.selected_id = p.id
        sync_profile_views(true)
        log_prof("imported from clipboard -> '" .. p.name .. "' (" .. p.id .. ")")
        set_feedback({ key = "p.im_ok", vars = { name = p.name } })
        return true
    end

    ctx.import_from_folder = function()
        local imported, skipped, err = profiles.import_from_folder()
        if err then
            set_feedback({ key = "p.if_e", vars = { err = tostring(err) } })
            return false
        end
        if #imported > 0 then
            prof_ui.selected_id = imported[#imported].id
            sync_profile_views(true)
        end
        local log_msg_s = string.format("Imported %d profile(s) from data/imports/", #imported)
        if skipped > 0 then
            log_msg_s = log_msg_s .. string.format(" (%d skipped)", skipped)
        end
        log_prof(log_msg_s)
        if skipped > 0 then
            set_feedback({ key = "p.if_sk", vars = { n = #imported, sk = skipped } })
        else
            set_feedback({ key = "p.if_ok", vars = { n = #imported } })
        end
        return #imported > 0
    end
end

function M.build(ctx)
    local w = ctx.w
    local T = ctx.T
    local prof_ui = ctx.prof_ui

    local p6 = ctx.panels.p6
    if p6 then
        p6:set_title(T("p6"))
        p6:clear()
    else
        p6 = bsx.ui.panel(T("p6"), {
            title = T("p6"),
            width = 480,
        })
        ctx.panels.p6 = p6
    end

    w.s6 = p6:text(T("p.rdy"))
    w.p6_action = p6:text(ctx.clip_str(prof_ui.feedback or T("p.rdy"), 240))
    w.p6_autoload = p6:checkbox(T("p.al"), prof_ui.auto_load_on_click ~= false, function(v)
        prof_ui.auto_load_on_click = (v == true)
        if prof_ui.auto_load_on_click then
            ctx.set_profile_feedback({ key = "p.al_on" }, false)
        else
            ctx.set_profile_feedback({ key = "p.al_off" }, false)
        end
    end)
    p6:tooltip(T("p.al.tip"))

    p6:section(T("s.p1"))
    local labels, ids, sel_idx = ctx.build_listbox_items()
    prof_ui.list_ids = ids
    w.p6_list = p6:listbox(T("p6"), labels, {
        height = 200,
        searchable = true,
        selected = sel_idx,
    }, function(idx)
        local id = prof_ui.list_ids[idx]
        if not id then return end
        local prev_sel = prof_ui.selected_id
        prof_ui.selected_id = id
        if prof_ui.auto_load_on_click ~= false then
            if ctx.cfg.mod_enabled and not prof_ui.apply_error and ctx.profiles.get_active_id() == id
                and not ctx.profiles.is_modified(ctx.cfg) then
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
            prof_ui.name_buf = ctx.profile_display_name(p)
            prof_ui.notes_buf = ctx.profile_display_notes(p)
            prof_ui.user_edited_inputs = false
            if w.p6_name then p6:set_value(w.p6_name, prof_ui.name_buf) end
            if w.p6_notes then p6:set_value(w.p6_notes, prof_ui.notes_buf) end
            local pname_var = { _pid = p.id, _fb = p.name }
            local pnotes = ctx.profile_display_notes(p)
            if pnotes and #pnotes > 0 then
                local bi = (p.builtin_id and not p.user_modified and ctx.P.builtin_i18n) and ctx.P.builtin_i18n[p.builtin_id] or nil
                local notes_var = (bi and bi.notes_key) and { _key = bi.notes_key, _fb = p.notes or "" } or pnotes
                prof_ui.feedback_spec = { key = "p.sel_nt", vars = { name = pname_var, notes = notes_var } }
            else
                prof_ui.feedback_spec = { key = "p.sel_n", vars = { name = pname_var } }
            end
            prof_ui.feedback = ctx.render_spec(prof_ui.feedback_spec)
        end
        ctx.sync_profile_views(false)
    end)
    p6:tooltip(T("p.lst.tip"))

    p6:button(T("p.ld"), function()
        if not prof_ui.selected_id then
            ctx.set_profile_feedback({ key = "p.no_ld" })
            return
        end
        ctx.load_profile_by_id(prof_ui.selected_id)
    end)
    p6:tooltip(T("p.ld.tip"))
    p6:same_line()
    p6:button(T("p.sv"), function()
        ctx.save_active_profile()
    end)
    p6:tooltip(T("p.sv.tip"))
    p6:same_line()
    p6:button(T("p.rv"), function()
        ctx.revert_active_profile()
    end)
    p6:tooltip(T("p.rv.tip"))

    local init_p = prof_ui.selected_id and ctx.profiles.get(prof_ui.selected_id) or nil
    if not prof_ui.inputs_initialized or not prof_ui.user_edited_inputs then
        prof_ui.name_buf = init_p and ctx.profile_display_name(init_p) or ""
        prof_ui.notes_buf = init_p and ctx.profile_display_notes(init_p) or ""
        prof_ui.inputs_initialized = true
    end

    w.p6_name = p6:input_text(T("p.nm"), prof_ui.name_buf, function(txt)
        prof_ui.name_buf = txt or ""
        prof_ui.user_edited_inputs = true
    end, { live = true })
    p6:tooltip(T("p.nm.tip"))

    w.p6_notes = p6:input_text(T("p.nt"), prof_ui.notes_buf, function(txt)
        prof_ui.notes_buf = txt or ""
        prof_ui.user_edited_inputs = true
    end, { live = true })
    p6:tooltip(T("p.nt.tip"))

    p6:section(T("s.p2"))
    p6:button(T("p.so"), function()
        ctx.save_over_selected_profile()
    end)
    p6:tooltip(T("p.so.tip"))
    p6:same_line()
    p6:button(T("p.cr"), function()
        ctx.create_new_profile()
    end)
    p6:tooltip(T("p.cr.tip"))
    p6:same_line()
    p6:button(T("p.rva"), function()
        ctx.reset_all_vanilla()
    end)
    p6:tooltip(T("p.rva.tip"))

    p6:section(T("s.p3"))
    p6:button(T("p.rn"), function()
        ctx.rename_selected_profile()
    end)
    p6:tooltip(T("p.rn.tip"))
    p6:same_line()
    p6:button(T("p.dp"), function()
        ctx.duplicate_selected_profile()
    end)
    p6:tooltip(T("p.dp.tip"))
    p6:same_line()
    p6:button(T("p.dl"), function()
        ctx.delete_selected_profile()
    end)
    p6:tooltip(T("p.dl.tip"))

    p6:button(T("p.sst"), function()
        ctx.set_selected_startup()
    end)
    p6:tooltip(T("p.sst.tip"))
    p6:same_line()
    p6:button(T("p.cst"), function()
        ctx.clear_startup_profile()
    end)
    p6:tooltip(T("p.cst.tip"))

    p6:button(T("p.rdf"), function()
        ctx.restore_default_profiles()
    end)
    p6:tooltip(T("p.rdf.tip"))
    p6:same_line()
    p6:button(T("p.rbi"), function()
        ctx.refresh_builtin_profiles()
    end)
    p6:tooltip(T("p.rbi.tip"))

    p6:section(T("s.p4"))
    p6:button(T("p.exf"), function()
        ctx.export_selected_to_file()
    end)
    p6:tooltip(T("p.exf.tip"))
    p6:same_line()
    p6:button(T("p.cpj"), function()
        ctx.copy_selected_json()
    end)
    p6:tooltip(T("p.cpj.tip"))

    p6:button(T("p.imc"), function()
        ctx.import_from_clipboard()
    end)
    p6:tooltip(T("p.imc.tip"))
    p6:same_line()
    p6:button(T("p.imf"), function()
        ctx.import_from_folder()
    end)
    p6:tooltip(T("p.imf.tip"))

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
