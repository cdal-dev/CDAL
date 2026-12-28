# BSX Overlay (Experimental, opt-in, default off)

**Experimental, disabled by default.** Can conflict with the Steam overlay when
FSR frame generation is active. Installing the DLL does not enable it. Only an
explicit `[Overlay] Enabled=1` in `BSX/plugins/BSX.Overlay.dll.ini` opts in;
this key does not belong in `bsx.ini`. Absent/0, invalid values or a missing
configuration API leave it inert: one off log, no worker/watchdog, no
subscriptions/hotkeys/WndProc, and no DXGI, FidelityFX or ID-76 hooks. This also
gates ReShade registration. Restart after changing it.

`BSX.Overlay.dll` is an optional status window, settings editor and sandboxed Lua console.
It shows the running BSX version/API, CDAL version/database build, each discovered
plugin's state/reason/`set_status` text, each Lua script's state/permission/reason,
and a bounded tail of `BSX/bsx.log`. The optional frame-generation observer uses
existing CDAL ID 76; no new ID or game signature is added. It subscribes to BSX's
existing FRAME event.

## Build and use

1. From `0.8.0` on, `CDAL-BSX-<version>.zip` ships default-off `BSX.Overlay.dll` alongside `BSX.Overlay.dll.ini` (`Enabled=0`) and `BSX/licenses/`. To build from source on Windows x64 with MSVC and CMake 3.28+, configure from the repository root:
   `cmake -S . -B build -DCDAL_BUILD_BSX_OVERLAY=ON -DCDAL_BUILD_BSX_LUA=ON`.
   Both optional switches default OFF. Lua is optional for the status window.
2. Build with `cmake --build build --config Release -j 4`.
   FetchContent pins ImGui 1.91.9b-docking (`52fe0a05a7b1aa180a202bb24f0f2a049a9c1b7d`)
   and ReShade 6.5.1 headers (`f1332dfe8fb1c61a726d53af069cc2a2fcacae7f`). It does
   not build or ship ReShade. FidelityFX API headers are pinned separately below;
   no AMD binaries are built or shipped. Include the root licence, legacy licence and
   third-party notices with any permitted distribution.
3. To test in game, put `BSX.Overlay.dll` (and `BSX.Overlay.dll.ini`, `BSX/licenses/`) in `BSX/plugins` beside
   the optional `BSX.Lua.dll`, with the matching updated BSX loader.
   The updated overlay requires BSX API 3 and `[BSX] Keys=1`
   (default) plus the explicit opt-in in step 4. Restart to read ini changes.
   After opting in, press F10 to toggle; the X closes
   the window. Focus/reset observations close it too. Click **Pin & Play** (or press `Shift+F10`)
   to keep the overlay visible on screen as a click-through window while mouse and keyboard return
   to the game (`F10` then switches between **Edit** and **Play**, and `Shift+F10` hides/shows it).
   Dragged Mini HUD window positions save automatically to `BSX/plugins/BSX.Overlay.hud.ini` on the
   game thread and restore on reload. Scripts can also create solo floating HUD panels via
   `bsx.ui.hud(title, { solo = true, hide_when_closed = true, w = 560, h = 840 })` or `panel:set_solo(true)`:
   while any non-paused solo panel is active and the overlay is open, the main BSX window stays hidden
   so the floating editor window has the screen (with a compact top-right **BSX Menu** / **X** bar to
   reopen the main overlay at any time, and a **Hide Menu** button in the top bar to return to solo mode);
   setting `w`/`h` makes the floating window resizable while interactive, and `hide_when_closed = true`
   hides it when the overlay closes (while keeping it visible in click-through Play-Through mode).
4. Only for an explicitly chosen experimental test, opt in with this in
   `BSX/plugins/BSX.Overlay.dll.ini` (remove `Enabled=1` to disable it next launch):

   ```ini
   [Overlay]
   Enabled=1
   Backend=auto
   Theme=crimson
   UiScale=100
   OverlayAlpha=96
   ShowDevTabs=0
   ToggleKey=F10
   LogLines=200
   Debug=0
   StartOpen=0
   DefaultTab=Mods
   HdrPaperWhiteNits=200
   KeepVisible=0
   PinnedAlpha=78
   Language=auto
   ```

   `Backend` accepts `auto`, `detached`, `dx12`, or `reshade` (case-insensitive, default `auto`). `auto` selects the **Detached DirectComposition** backend on Windows 10/11 when DWM composition is active, falling back to `reshade` and then `dx12` if D3D11 or DirectComposition setup fails. Detached mode runs on a dedicated thread using `d3d11.dll` and `dcomp.dll` loaded directly from `System32` (preventing proxy DLL hijacking from `bin64/`), installs **zero DXGI/DX12/ID-76 hooks** on the game, eliminates FSR/DLSS/XeSS Frame Generation flicker and Steam Overlay swap-chain interaction, and keeps game focus intact via `BSX.WindowInput/1`. Tradeoffs: detached mode targets borderless windowed / DX12 flip-model presentation (use `Backend=dx12` or `Backend=reshade` for exclusive fullscreen), and OBS **Game Capture** does not record the separate overlay window (use OBS **Window Capture** / **Display Capture**, or switch to `dx12` / `reshade`). Changing `Backend` requires restarting the game.

   `Theme` accepts `crimson` (default **Crimson Dark**), `slate` (**Slate Neutral**), `high_contrast` (**High Contrast**), or `obsidian_gold` (**Obsidian Gold**). All four themes distinguish actions, input fields and selected tabs. Custom controls using the palette's control, hover and pressed colors adapt to light or dark surfaces. `UiScale` defaults to `100` percent. Choose `85` to `175` or `auto` for monitor DPI and viewport height. `OverlayAlpha` accepts `50` to `100` (default `96`) for interactive window opacity, and `PinnedAlpha` accepts `20` to `100` (default `78`) for play-through opacity. `ShowDevTabs=0` starts in **Player**. Choose **Advanced** for developer tabs and bulk actions. **Player** returns to Mods. This preference uses `ShowDevTabs` and survives restarts.

   `ToggleKey` accepts `Insert` or `F1` through `F12`, case-sensitive; invalid
   values fall back to F10. `LogLines` accepts 1-1000; invalid values fall back to
   200. `KeepVisible=1` (saved automatically by **Pin & Play**) keeps the overlay
   visible on screen while toggling between **Edit** and click-through **Play** on
   `ToggleKey` (`Shift+ToggleKey` hides/shows). `HdrPaperWhiteNits` accepts 80-1000 (default `200`) and scales UI paper-white
   luminance when compositing onto HDR scRGB (`R16G16B16A16_FLOAT`) or HDR10 PQ
   (`R10G10B10A2_UNORM` + `RGB_FULL_G2084_NONE_P2020`) swap chains in the DX12 backend (Windows DWM tone-maps the detached window automatically using Windows SDR brightness). `Language` defaults to `auto` and acts only as a startup compatibility fallback when `[BSX] Language` in `BSX/bsx.ini` is `auto`; selecting a language inside the overlay persists `[BSX] Language` through `BSX.Locale.Control/1` and resets any non-auto `[Overlay] Language` back to `auto` (see [Multi-language support, fonts and RTL](#multi-language-support-fonts-and-rtl)). Parsing uses the BSX startup ini snapshot, including its whitespace,
   duplicate-key and comment rules. The log reader reads at most 256 KiB and
   discards a partial leading line. A missing log is reported in the panel.
   Set `Debug=1` for the presentation/input counters described below, set
   `StartOpen=1` to open the overlay immediately once startup discovery succeeds
   (default `0`, useful for unattended verification without key injection), and
   use `DefaultTab` (`Mods`, `Hotkeys`, `Settings`, `Status`, `Tools`, `Console`, `Log`, `All`, or `0` to `6`,
   default `Mods`) to choose which tab opens first; other
   values keep each flag off or default. Restart after changing startup settings.
5. Press **F10 → Mods** and choose a mod. Pick **In Hub** or **Own Window** in Player or Advanced. The player page and original panels stay together. **Move to Hub** returns the whole window. **Pin** in the hub marks a favorite.
6. Choose **Set shortcut** and press a key to show or hide this mod. Click its key to rebind it. Backspace clears the binding and Esc cancels. Avoid the mod's own controls. **Hotkeys** lists assignments and conflicts.
7. For hands-on changes, use **Pin & Play** in the window you want to keep. Move the camera with the game controls. Tap **F10** to edit the same tab, then press **F10** or **Esc** to play again. **Unpin** stops this behavior. Press **Shift+F10** to hide the pinned window and again to restore it during play. After closing it, use its shortcut or choose **F10 → Mods → Open Window**. The hint follows your configured overlay key. An active editor, popup or shortcut capture takes priority over Esc.
8. The hub and standalone windows remember their geometry in `BSX/plugins/BSX.Overlay.hud.ini`. Use **Settings → Reset Window & HUD Positions** to recover a missing window. On Detached and DX12, short pages use only the height they need. The pose browser shows packs beside results when space allows. Resize to see more entries or additional columns. Narrow windows stack the lists and wrap tabs.

Retained `bsx.ui.panel` windows registered by `lua_api: 4+` scripts render through `get_service("BSX.Lua.UI/6")` (falling back to `UI/5`/`UI/4`/`UI/3`/`UI/2`/`UI/1`, up to 64 panels / 128 widgets per panel with expanded `set_theme`, `text_wrapped`, `separator_text`, `spacing`/`indent`/`unindent`, `begin_disabled`/`end_disabled`, `begin_form`/`form_row`/`end_form` with hidden labels via `""`/`##` inside forms/tables, sized/resizable floating HUDs, searchable categorized `listbox` up to 2048 entries, `set_next_width`, auto-unwound `push_color`/`pop_color`, live `input_text`, `same_line`, `progress`, `combo`, `hotkey`, `color`, tabs, `begin_child`/`end_child`, `begin_table`/`table_row`/`table_cell`/`end_table`, `tree`/`end_tree`, `drag_float`, `multiline`, `colored_text`, `tooltip`, and `section`/`end_section` across Detached, DX12, and ReShade; overflow strings for `tooltip`, `text`, `text_wrapped`, and `colored_text` up to 512 UTF-8 bytes and `combo`/`begin_table` item lists up to 2048 UTF-8 bytes are fetched via `copy_list_items`; right-labeled controls automatically fit within the available panel width so labels stay visible at the right border). The **Advanced** view provides **Reload All** plus per-script **Reload**, **Pause** / **Resume**, **Filter mods**, and 1-click `[Approve Changes & Reload]` banners via `get_service("BSX.Lua.Approval/3")` (falling back to `Approval/2` and `Approval/1`; native scripts still require manual INI SHA-256 approval), **Revoke approval** on an approved mod's row, which reloads it without its changes, while `BSX.Overlay.UI/1` ([ui.h](../include/bsx/ui.h)) renders native C/C++ plugin panels, `get_service("BSX.Lua.Toast/1")` draws click-through fading corner toasts, `get_service("BSX.Lua.Draw/4")` (falling back to `Draw/3`/`Draw/2`/`Draw/1`, up to 4096 foreground primitives including `triangle`, `image`, `measure_text`, `world_line`, `world_circle`, `world_sphere`, Windows/custom TrueType font slots (`sans`/`bold`/`impact`/`serif`/`mono`/`condensed`/`black`/`fantasy`/`cinematic`/`gothic`/`tactical`/`display`/`medieval`/`wide`/`clean`/`custom` via `BSX/fonts/custom.ttf`, falling back automatically to the active UI font when a stylized font lacks a glyph), and native `shadow`/`outline`/`heavy` styles, refreshed per Present) renders 2D/3D primitives even when the menu is closed, and `get_service("BSX.Lua.Textures/1")` decodes up to 512x512 RGBA8 images.

### Editing a script in Mods

Select a script by its display name. **Pause**, **Resume** and **Reload** follow its reported
state even when its name contains a colon. In **INI Settings**, **Save & Reload** writes only
the entries you changed. Longer keys or values that exceed the [settings service limits](../../docs/guides/INTEROP.md)
stay in the file and can be edited directly in `settings.ini`.

C and C++ plugins that [describe their settings](../README.md#settings-for-c-and-c-plugins) get a page in the same list, saved as you change it, with **Reset Defaults**. The page says when a change only applies at the next game start, and why a save failed.

### Approving a script in Mods

After a click on **Approve & Enable** or **Approve Changes & Reload**, the line at the top of **Mods** says what happened:

1. **Approved and queued reload** (yellow): the approval is saved and the script is about to reload. Nothing has run yet.
2. **Approved and enabled ... (active now)** (green): the script has reloaded and is on, with its changes.
3. **Approved ..., but its changes aren't active** (red): the approval is saved, but the script is off, paused or read-only. The line ends with the reason, for example `off: requires missing script 'base'`. Point at the script's state for the full error, fix it, then press **Reload**. You don't need to approve again unless the files change.

If the approval itself is refused, the reason is shown in red and nothing changes. An approval only covers the files the line was shown for: when newer files wait by the time you click, it is refused, and you can look again and approve those. With an older BSX Lua, a click on a line that is no longer waiting is refused too.

**Revoke approval** answers in the same place, in green, while the script reloads and runs read-only.

Each line goes away by itself when it no longer describes the script: its state changes, other files wait for approval, the script is removed, or, for a refusal, you press **Reload**. A refusal stays while the page catches up with what made it fail; only a change after that ends it. Long reasons wrap, and so does the line that asks for approval; its button moves to a new row when the window is narrow. The line follows the overlay's language, except for the script's own error and a refusal's reason, which stay as they were reported.

Restart the game after approving a change to `CoSave` in `BSX/bsx.ini`; the line says so when the script asked for it.
In interactive mode, both DX12 and ReShade provide cursor position, buttons and hover
state to scripts through `bsx.ui.mouse()`.

## Design a player page

Use matching builds of Companion and BSX Overlay. Designer uses the Detached and DX12 renderer for the canvas. ReShade keeps the retained panels.

1. Open **Mod author tools → UI Designer** or launch Companion with `--ui-designer`. The dedicated `cdal-designer.exe` opens directly into a standalone canvas. Use the top-left **UI Designer** button to show or hide Companion navigation. Choose a mod or **Open folder**. **Mod Menu** edits the shared window and original controls. **Player page** edits the first tab. **Advanced** in the game still gives access to the original tools.
2. Use **Select** (V) and drag a button or slider. Drag a handle to resize. Use **Move UI** (M) to drag the entire window from any control. **Pan** (H), middle drag or Space and drag moves the view. Ctrl and the wheel zoom. Arrow keys nudge a selection. Use Shift for larger steps.
3. Choose **Layers** to find, reorder, rename, lock or hide elements. Shift-click or drag over empty space to select several. Alt-click cycles through overlapping layers. Use the toolbar to align, distribute, duplicate or group. **Make free layout** converts a measured flow into positioned layers. **Save part** keeps a selection in the local library.
4. Drag from **Insert** onto the canvas. **Mod** inserts a published control. Choose **Control** for its properties, **Style** for paint, or **Bind** for state and actions. **Browse styles** can turn a slider into a dial while preserving its bindings. To draw a path, choose **Pen** (P). Place points, then choose **Done**. Select the path and use **Edit points** to adjust it.
5. Choose **Preview** or **Test** to try interactions. Pause over a control to read its tooltip. Scroll inside a list to browse it. Once the list reaches its end, the next wheel step scrolls the panel. The helper replays up to 24 gestures against a local copy. **Reset test** clears the gestures. Script callbacks and gameplay run only in the game.
6. Designer starts with the game's last recorded resolution and DPI, plus the saved BSX scale, theme and opacity. **Auto** uses the overlay's DPI and height rules. Before the first recording, Designer uses the primary monitor, then 1920×1080 if unavailable. To refresh after a resize, leave the overlay open at the new size for a few seconds and choose **Display → Match game**.
7. For a different preview, choose a resolution up to 7680×4320. **Fit** shows the screen, **Focus** frames the UI and **1:1** shows physical pixels. Select **Mod Menu → Window Placement** to match the player’s hub or standalone window. **Display** also lets you test another scale, theme, opacity, language or layout without changing the game. Reopening Designer follows the game again. Under **Display → Overlay preview**, **Follow game** picks up theme changes while the menu or player page is open, including at a custom preview size. Choose a specific theme to keep it fixed. The player page retains its own palette. For a standalone window, check **Pin & Play preview** to see it during gameplay. An explicit design height takes priority over automatic fitting. Live values, the game scene, HDR, font availability and other mods can change the result. **Sketch** is an approximate fallback.
8. Choose **Save skin** to persist `BSX/ui_skins/<owner>.json`. **Push Live** saves the same file and asks the running Lua bridge to apply it immediately. With older bridges, Designer reports a file save. Keep the overlay open so it can reload the file on its next check, normally within half a second. Choose **Refresh** after upgrading the Lua host. **Live Hot-Reload** opts into automatic writes. **Use original panels** removes the custom tab from the draft.

In `bsx.skin/1`, `player_page` holds one `bsx.ui/1` surface. Its title names the tab. Bindings use the same owner's Lua controls, textures use the skin asset picker, and the complete skin must fit in 64 KiB. Set `player_page` to `false` to opt out. Omit it to use the built-in page when a single panel publishes all the required controls. [Camera Studio](layouts/camera_studio.json) pairs with Crimson Frame, [Time & weather](layouts/world.json) with World Controller and [Outfit shortcuts](layouts/wardrobe.json) with Wardrobe Presets. Without a match, the original panels remain available.

A plugin can do the same while the game runs, through the `BSX.UiSkin/1` service ([ui_skin.h](../include/bsx/ui_skin.h)). It exists only with `[Overlay] Enabled=1`. `set_skin_json` checks and applies a `bsx.skin/1` text for one owner and returns 0 with a reason when it refuses it; a nonzero `persist` also saves `BSX/ui_skins/<owner>.json`. `clear_skin` goes back to the original look, `get_skin_json` reads an owner's skin and `list_skins_json` lists the active ones. The calls work from any thread.

**Mod Menu → Style → Hub header** shows one **Window title** by default. Customize it, turn on **Logo and wordmark**, or add a **Mod banner**. If the title is hidden, Esc closes the hub. These map to `window.hub_title`, `wordmark`, `show_hub_title`, `show_brand` and `show_banner`. A banner uses `heading`, `subtitle` and `emblem` (`camera`, `compass`, `spark` or `sliders`). Moving the hub sets `place_hub` and captures the authoring scale in `placement_scale`. Use zero for fixed pixels. Other mods keep the player's shared layout.

### Responsive columns

Standard mod panels automatically use up to three columns in the hub and in their own window. No skin or Designer setup is needed. The overlay keeps headings with their settings, gives list browsers extra space and places runs of independent controls side by side. Make the window narrower to stack the same controls vertically. Shared actions after the last section stay below the columns.

Drag the window edge in **Mod Menu** or **Player page**. In Crimson Frame, Camera Studio puts field of view and roll beside movement and world speed. Widen **Character & Pose** to keep the catalog next to expression and bone controls. Narrow the window and the groups stack in reading order. Both placements follow the space inside the active panel at the chosen UI scale. When space is tight, choose a mod from the picker above the page. Widen the hub to restore the sidebar. Canvas zoom only changes the view.

- To adjust an original mod tab, open **Mod Menu → Window → Mod sections**. Set **Min column width** (340 logical pixels by default) or clear **Arrange sections in columns** to keep one column. The overlay respects hand-positioned controls, explicit tables and custom pages. The native Designer preview, Detached and DX12 share this layout. ReShade keeps its recorded layout.
- For a player page or standalone surface, insert a **Grid**, then add a **Card** or **Column** per group. Select the grid in **Layers**. Under **Layout**, set **Max columns**, **Gap** and **Min column width**. Camera Studio fits two 238 px columns plus a 12 px gap in 488 logical pixels inside the grid. The padding and window controls need additional space.
- Use a **Row** for controls of different widths. Fixed items keep their requested size while they fit. Flexible items share extra space by weight. **Stack on resize** wraps the next item when space runs out. Turn it off for a fixed strip. New grids and rows start with wrapping enabled. Existing files keep their layout unless you enable it.

With MCP, use `ui_patch` on a grid or row. For example, patch `camera_columns` with `{"min_column_width":280,"style":{"columns":2,"gap":12}}`. A missing or zero `min_column_width` keeps the original fixed layout. For original panels, use `ui_skin` with `{"window":{"section_min_width":360}}`. Omit the field for automatic columns or set it to zero to disable them. Test the same page at several window widths with `ui_render`.

### Setting rows and dividers

In **Mod Menu → Style**, use **Row dividers** under **Corners, Borders & Spacing** to change the lines between settings. They use the panel border color and take no extra height. Set the slider to zero to hide them. The skin stores this as `style.row_divider_opacity` from 0 to 1, with a default of 0.6.

For a player page or custom surface, drag **Divider** or **Vertical Divider** from **Insert → Layout** into a row, column or free layer. Resize the layer and use **Control** to choose direction, thickness, color, end inset and a solid, dashed or dotted line. Horizontal dividers can include a centered label. Use **Bind → Tooltip** to add help with line breaks.

In `bsx.ui/1`, set `kind` to `divider`. A short vertical rule between switches can use `{"kind":"divider","id":"between","vertical":true,"w":8,"h":32,"thickness":1,"stroke":"$border","style":{"padding":3,"stroke_style":"solid"}}`. Omit `vertical` for a horizontal rule and set `label` for a caption.

### Shape and interaction

**Standalone design** starts with [Photo mode](layouts/photo.json). Try the field of view, grid or letterbox controls in **Preview**. Choose **New design → Blank canvas** to start empty. Other templates include time and weather, outfit shortcuts, [Waypoint](layouts/waypoint.json) for marker settings, [Mixer](layouts/mixer.json) for audio faders and [Lens](layouts/lens.json) for aperture and focus. **More templates** includes Camera Studio, Focus and [Performance](layouts/performance.json) with sample data. To add your own images, go to **Assets**. For a standalone draft choose **Save to folder** first. The first save keeps the canvas and undo history open. Choose **Import Texture** and drag the image onto the canvas. To add another surface, select **Pages**. Inserted pages get separate local keys when a name is already in use. Controls connected to the same mod setting still operate together. If an untouched older sample opens as a Photo mode draft, **Original** restores the file view without writing.

**Theme** changes the palette while keeping dimensions, type and behavior. In **Mod Menu → Style**, choose **Player page theme** for the custom page or **Original panel presets** for the mod’s original controls. In **Style** or **Control**, choose a color source such as **Accent** or **Surface**. Choose **Fixed** to keep an individual color when switching palettes. Editing its hex value also fixes it. A palette change can relink unchanged colors on older templates. Custom paint stays in place. Use **Undo** to compare.

In a layer, `"fill":"$surface"` follows the document surface color. Other links include `$bg`, `$text`, `$text_muted`, `$border`, `$accent` and `$accent_secondary`. Use `$control`, `$hover`, `$pressed` or `$track` for derived shades. `$on_accent` and `$on_text` pick contrasting ink. Use literal `#RRGGBB` or `#RRGGBBAA` values in the document's `theme`. See [the palettes](layouts/palettes.json).

Use **Custom UI** for independent windows, HUDs, animations and script events. With a script folder open, save `ui.json` and use **Code** to generate bindings. Choose **Create Lua binding** for a new `main.lua`. If a script already exists the Designer creates `ui_binding.lua` instead. Add `require("ui_binding")` to your `main.lua` to load it. If both files contain other code use **Copy** and merge the changes in Lua Scripter. Saving a document alone does not mount it.
The Lua and C++ examples use the visibility and initial state from `ui.json`. Lua can mount on reload without `world_ready`. A button can change several values in one click. Use `ev.raw.bind` to identify each change and check `ev.value ~= nil` so turning a switch off reaches the script. Reserve `bsx.custom_ui.set_state` for deliberate updates. Sending an old copy of the entire state can undo the player's last change.

- Use layout units or size a surface relative to the viewport. In JSON, `w_pct: 0.5` means half the viewport width. `h_pct` works the same way. Leave these out for fixed sizes. Use `floating: true` and `x`, `y` on a direct surface child or use a stack. In a row, `flex` shares remaining space. `offset_x`, `offset_y` move a control while keeping its slot.
- For labels, headings and buttons choose horizontal and vertical alignment in **Style**. Set `style.text_overflow` to `wrap`, `clip`, `ellipsis` or `shrink`. Scale to fit reduces long names and adds dots if they still exceed the width.
- Choose square, rounded, pill or cut edges. Set `style.corners` clockwise from top left. `border_edges` selects sides (`"tb"` selects top and bottom), `stroke_style` selects solid, dashed or dotted lines and `gradient_angle` sets fill direction. A button can carry a texture and an `icon`. A standalone icon is also a layer.
- A `ring` with `dial: true` accepts input. Adjust angles, segments, caps, radius, thickness, pointer, colors and texture. A `slider` supports horizontal or vertical tracks, continuous, bipolar, segmented, ruler, wave and dot styles, a custom `thumb_src`, up to 128 ticks, a power `response` and `reverse`. A local `bind` receives stepped changes. A `bind_widget` uses the published range.
- For a custom hit area, layer a button with `hide_label: true` over artwork. Set `toggle_state` to a boolean key or `step_state` to `{"key":"page","by":1,"min":0,"max":3,"wrap":true}`. `set_state` assigns up to 16 local values. `selected_when` controls `style.selected_bg` and `style.selected_color`. Use `visible_when` to switch views and `disabled_when` to disable controls. Connect an `action_widget` separately to affect the mod.
- A `chart` plots up to 128 numbers in `samples` and an optional `compare` series for line or area plots. Choose `area`, `line`, `bars`, `dots`, `spokes` or `donut` for `plot`. Edit the table or paste values. Set `options` for labels and `colors` for individual marks. Script arrays at `data_bind` and `compare_bind` override sample values. A click or drag writes the zero-based selected index to `bind`. Leave it blank for a read-only chart. To change one live point, bind a slider to its zero-based index such as `budget.1`. Assign the array in `state` or from the script first. The overlay leaves the other entries intact.

### Design with MCP

Open an authoring folder in UI Designer. Select **MCP** and copy the configuration into a stdio MCP client. Companion locates its bundled server when it starts. After moving Companion or switching projects, copy the new configuration and restart the server. The equivalent command is `cdal-studio mcp --ui-root "D:\Mods\MyMod"`. Without a folder, use in-memory templates. The server keeps one draft per session. Save before starting or opening another draft.

1. Call `ui_catalog` to discover templates, palettes, paint links and properties. In an empty folder call `ui_new` with `{"template":"photo"}`. To resume an existing file, use `ui_open` with `{"file":"ui.json"}` or `{"file":"skin.json"}`.
2. Use `ui_inspect` to find IDs. Try `ui_patch` with `{"target":"photo","patch":{"style":{"corners":[0,18,0,18]}}}`. Use `ui_insert`, `ui_move`, `ui_duplicate` and `ui_delete` for structure, `ui_assets` for available files and `ui_bind` for behavior. `ui_batch` applies up to 64 edits together or rolls them all back. `ui_undo` and `ui_redo` step through edit history.
3. Try `ui_theme` with `{"preset":"studio_light","colors":{"accent":"#A52645"}}` and `ui_restyle` with `{"target":"fov","component":"ruler"}`. In a batch, use `"op":"theme"`. Use `ui_component` to add a part, `ui_transform` to move several layers, `ui_point` to edit one vertex or `ui_sample` to change a chart value.
4. Use `ui_new` with `{"template":"camera_studio","owner":"crimson_frame"}` for a player page. Supply `bind_owner` instead of `owner` to keep matching widget links on a standalone document. Templates without an owner use local controls. `ui_skin` wraps one surface or edits a mod header. `ui_controls` runs the selected script in the offline mock world and supplies its published controls to the preview.
5. Call `ui_render` with `{"width":3840,"height":2160,"design":{"gestures":[{"target":"grid","from":[0.92,0.5]}]}}` to inspect native pixels, bounds, events and local state. For a drag, try `{"target":"fov","from":[0.6,0.8],"to":[0.2,0.8]}`. Coordinates are fractions of the target bounds. Each gesture uses the layout after the preceding gesture. Preview inputs leave the saved document alone. To check a standalone player page at 100% use `{"mode":"solo","width":3440,"height":1440,"ui_scale":100,"design":{"playing":true}}`. To inspect an original tab, pass its `active_panel_id` from `ui_controls`. Use `design.hover` with an `[x,y]` pair in output pixels to preview a tooltip after replay without clicking.
6. Call `ui_save`. The server writes only the selected folder's `ui.json` or `skin.json` draft. If another editor changed it, reopen and reconcile your edits. In Companion choose **MCP → Load ui.json** or **Load skin.json**. **Export skin.json** shares a local player page with the client. **Save skin** applies a reviewed skin separately. Designer tools need no `--allow-deploy`.

## BSX Custom UI Framework (`BSX.CustomUI/1`, schema `bsx.ui/1`)

When `[Overlay] Enabled=1`, `BSX.Overlay.dll` also registers the append-only `"BSX.CustomUI/1"` service ([`bsx/custom_ui.h`](../include/bsx/custom_ui.h)) for declarative GPU vector interfaces authored in `"bsx.ui/1"` JSON (`ui.json`). When `Enabled=0`, the service is not registered and the overlay stays completely inert.

- **Surfaces and widgets:** Supports 9-point anchored `window`, `drawer`, `hud`, `radial`, and `card` surfaces with enter animations (`fade`, `slide_right`, `slide_left`, `scale`, `none`), theme tokens, gradients, custom border width/radius, soft drop shadows, 9-slice image borders, layout containers (`column`, `row`, `grid`, `stack`, `card`, `tabs`, `tab`, `section`, `scroll`, `spacer`, `divider`), custom vector controls (`label`, `heading`, `badge`, `button`, `toggle`, `slider`, `segmented`, `dropdown`, `color`, `input`, `hotkey`, `xy_pad`), gauges and visuals (`ring`, `bar`, `radial_menu`, `image`, `shape`), and safe `visible_when` / `disabled_when` expressions over per-document JSON state.
- **Bounds and path confinement:** Hard limits cap active state at `32` documents, `16` surfaces per document, `512` nodes per document, `256 KiB` per JSON payload, `256` queued events, and `64` WIC-decoded images (`max 2048x2048`, loaded via Windows Imaging Component with no extra DLL dependencies). Mod-bundled `.ttf`/`.otf` fonts and images resolve strictly inside `asset_root_utf8` (rejecting `..`, drive letters, UNC paths, and absolute paths).
- **Threading and live preview:** Event callbacks and `poll_events_json` batches deliver on `BSX_EVENT_FRAME` (never on DX12 Present or the DetachedOverlay render thread). Custom surfaces render in both the Detached DirectComposition and standalone DX12 backends, automatically activating overlay input routing while an interactive custom surface is open. CDAL Companion's **Visual UI Builder** pushes live edits and preview state directly over DevBridge (`custom_ui_push`, `custom_ui_state`, `custom_ui_status`) while `[Lua] DevMode=1` is active.

## Multi-language support, fonts and RTL

`BSX.Overlay.dll` supports all 15 Crimson Desert text languages (`ENG`, `GER`, `FRE`, `SPA-ES`, `SPA-MX`, `ITA`, `POL`, `POR-BR`, `RUS`, `TUR`, `JPN`, `KOR`, `ZHO-CN`, `ZHO-TW`, `ARA`). By default it tracks the game's language live via `BSX.Locale/1` (see [Game language and `BSX.Locale/1`](../README.md#game-language-and-bsxlocale1)).

- **Switching languages in game:** Open **Settings** (or **Tools -> Status -> Overlay**, or click the `[CODE]` shortcut in the top tab bar) and choose either **Same as the game** (`auto`) or any of the 15 languages from the **Language** combo box. Changing the selection updates `BSX.Locale/1` live via `BSX.Locale.Control/1`, persists `[BSX] Language=...` atomically in `BSX/bsx.ini`, and resets any legacy non-auto `[Overlay] Language` in `BSX.Overlay.dll.ini` to `auto`. All 15 overlay catalogs live in `bsx/overlay/locales/*.json` and compile into the generated `bsx/overlay/locale_tables.inc` table (`python -m cdal_tools gen`, validated by `python -m cdal_tools validate --check-generated`).
- **5-profile font atlas, UI scaling, and live rebuild:** The Detached D3D11 and standalone DX12 renderers resolve an optional user font override at `BSX/fonts/ui.ttf` before installed Windows system fonts via `SHGetKnownFolderPath(FOLDERID_Fonts)` (`%WINDIR%\Fonts` fallback) across 5 atlas profiles: `Base` (`segoeui.ttf` -> `arial.ttf` -> `tahoma.ttf`, covering Latin-1, Latin Extended-A for `POL`/`TUR`, Cyrillic for `RUS`, and Arabic Base plus Presentation Forms A/B for `ARA`), plus on-demand CJK merge profiles `Jpn` (`YuGothM.ttc`/`YuGothR.ttc`/`meiryo.ttc`/`msgothic.ttc`), `Kor` (`malgun.ttf`), `ZhoCn` (`msyh.ttc`), and `ZhoTw` (`msjh.ttc`). Font size scales with `UiScale` (`round(16 * ui_scale)`, clamped `13` to `32` px), and changing `UiScale` or switching into or between CJK profiles fences in-flight GPU work (`idle(true)`, 500 ms bound in DX12), shuts down and reinitializes the backend cleanly between frames so no SRV descriptor leaks, builds only the active profile's glyph set, and releases CPU staging buffers after upload. Switching among all 11 non-CJK languages needs zero GPU atlas rebuild. When `bsx.draw.text` requests a stylized draw font that lacks a glyph in the active script, the renderer falls back to the active UI font automatically.
- **Arabic (`ARA`) shaping and RTL:** Arabic display text passes through a zero-dependency contextual shaper and visual RTL helper (`bsx/overlay/bidi_arabic.hpp`: U+0621..U+064A joining to Presentation Forms-B, 4 mandatory Lam-Alef ligatures, tashkeel stripping, simplified UAX #9 L2 visual run reversal, and bracket mirroring) at the ImGui draw boundary (`WidgetsV1`, panel titles, toasts, and foreground draw labels). Text that takes several lines is broken into lines first, and each line is then put in visual order, so the first line holds the start of the sentence. Editable `InputText` buffers stay unshaped in logical order, ImGui `##`/`###` ID suffixes remain intact, and non-Arabic text takes a zero-allocation ASCII fast path.
- **ReShade font fallback:** Because ReShade owns its ImGui font atlas, the ReShade path probes `ImFont_FindGlyphNoFallback` on ReShade's active font for the active language's sample glyphs. When ReShade's font lacks those glyphs, the overlay falls back its own UI chrome to `ENG` (leaving `BSX.Locale/1` reporting the real language for mods), logs once to `BSX/bsx.log`, and displays a hint in **Status -> Overlay** pointing to `ReShade.ini` font settings.
- **Stable state across language switches:** ImGui `##` IDs, collapsible `ui.header` state, Lua tab/section IDs, and dragged Mini HUD window positions (`BSX.Overlay.hud.ini`, keyed by `panel_id`) stay stable when a panel or tab title changes language.

## Console boundary

The overlay uses `get_service("BSX.Lua.Console/1")`, declared in
[`../include/bsx/lua_service.h`](../include/bsx/lua_service.h). There is no link to BSX.Lua.dll and no Lua
execution in a render callback. Missing, older or disabled Lua hosts leave an
explicit unavailable message. The table is reacquired on each use.

The console retains the host's safe-tier whitelist, guarded memory APIs and
time/memory limits. It declares **no game IDs or site packs**: game helpers that
require them refuse. FFI, arbitrary native calls and raw writes stay absent.
Console filesystem operations, event subscriptions and timers are disabled.
`print` and returned primitive values are captured without invoking `__tostring`;
`bsx.log` also reaches `bsx.log` under `[<console>]` and retains its rate limit.
At most eight 4096-byte, NUL-free text chunks can wait; output retains at most
32 KiB. Ordinary syntax/runtime errors leave the console usable. Timeout, memory
exhaustion or a poisoned native state switches it off until restart and leaves
other scripts running. Native faults retain the existing host safeguards.

The default is read-only. The player can explicitly opt in by adding
`[Console]` and `Changes=1` to **BSX.Lua.dll.ini** (not the overlay ini), then
restarting. This is permission for interactively entered console text, not a
script-folder/hash approval and not a permission a service client can grant.
It exposes only the host's existing typed change helpers. Under default
`[Lua] ServerCommands=0`, `game.stats.add` still returns
`stat request semantics and FRAME calling context are not verified` without a
game pointer walk or native call. Console approval does not approve other scripts.

The console has no native-tier opt-in in this revision. Interactive text has no
static-file SHA-256 snapshot to approve: `[Native]` / `[Native.SHA256]` entries,
including an entry named `<console>`, never apply to it. `Changes=1` does not
expose `ffi`, `require`, `mem.write_*` or `cdal.patch`; use a separately reviewed
and approved native script for those operations. Native scripts retain their
`native: safety promises off` status in the overlay and are not labelled read-only.
Main's API-3 read helpers are available in the console, including callable
`game.stats` with `.read`, but their existing declared-ID and ownership checks
still apply. No console IDs/packs are declared automatically.

## Rendering, input and lifetime

`bsx_plugin_load` first reads `Enabled` from the host's existing per-plugin INI
snapshot. Without opt-in it logs the one off line and returns with no App or
workers. With opt-in it copies the BSX interface, registers available overlay
services and schedules discovery and an independent watchdog. The worker reads
the rendering settings, subscribes to `FRAME` and sets up ReShade or DXGI.
Plugin load makes no DXGI/D3D calls and never joins discovery. Discovery
creates no dummy window, factory, device, queue or swap chain.

The standalone worker waits for an already-loaded `dxgi.dll` and hooks its
`CreateDXGIFactory`, `CreateDXGIFactory1` and `CreateDXGIFactory2` exports. It does
not load DXGI itself. After the game's calls return, observers read those real
factories' vtables and install the four swap-chain creation hooks. A successful
creation callback copies the returned interface's address token, HWND and method
addresses into a bounded queue, retaining only the supplied queue object. It
does not AddRef the swap chain or call its methods. The worker waits for a later
FRAME, queries the direct queue and installs the copied Present/Resize hooks.
A live Present supplies additional interface method addresses for the worker;
ResizeBuffers1 must be hooked before readiness. No worker dereferences a stored
swap-chain address. **ExecuteCommandLists and D3D12Core are never hooked.**
Every DXGI detour forwards exactly once with unchanged caller arguments,
parameter/output pointers and native HRESULT. Observation/cleanup exceptions
cannot replace that result. In particular, Present1 no longer replaces dirty
rectangles or scrolling parameters; partial-presentation UI artifacts remain a
possible limitation. No game presentation request is expanded to hide them.
This FRAME milestone does not prove the game's private initialization finished;
discovery creates no GPU resources. All hooks use
CDAL `FunctionHook::install_at`, owner `BSX.Overlay`, priority 0. Original calls
run outside discovery locks. If the discovery lock is busy, the observer can
queue factory methods for the worker to hook later.
Nested Present/Present1 calls draw once.

The watchdog allows **120 seconds from plugin load** for the overlay to receive
its first BSX `FRAME`. From that callback, the overlay has **30 seconds** to
finish discovery. Later frames do not extend the deadline. If the first
`FRAME` arrives 40 seconds after load, discovery has until 70 seconds after
load. Neither limit is an INI setting.

On timeout, look for `off: overlay discovery timeout` in `BSX/bsx.log`. The
message says whether the first `FRAME` arrived and how far discovery got.
On standalone DX12, distinguish waiting for swap-chain creation, waiting for a
later `FRAME` after observing creation, and waiting for a successful outer,
non-test `Present` on that chain. For more detail, see
[diagnostics](#frame-generation-and-diagnostics).

The watchdog can switch the overlay off even if no frames arrive or a worker
blocks. It leaves in-flight calls and resources alone. Installed hooks stay
pinned and forward calls. Late results cannot re-enable the overlay. Restart
the game to retry. While discovery is pending or the renderer is busy, `FRAME`
skips UI work.

The early-plugin flag increases the chance of observing factory/swap-chain
creation, but asynchronous setup can miss it. Pre-existing factories/chains,
unobserved creation paths, missing FRAMEs or absent successful Presents therefore time out; there
is no fallback factory creation, swap-chain search or same-device queue guess.
Reaching the game with the overlay off is a valid refusal, not an overlay pass.

Creation supplies the exact direct command queue; a successful game Present must
then witness that same chain. No queue is inferred from another chain or a shared
device. GPU initialization waits until the player opens the UI (F10 by default),
after discovery is ready. One primary visible process-owned HWND is selected. UI/model
construction and console dispatch run on the bound FRAME thread. Present only
renders the resulting ImGui draw data under the same mutex. One ImGui context
and one DX12/Win32 backend belong to this plugin. Each submission slot has its own
command allocator/list and fence value. The slot sequence matches ImGui's upload
buffer ring, independently of the swap-chain index. Present obtains
`GetCurrentBackBufferIndex` immediately before recording, acquires only that
buffer with GetBuffer, transitions that buffer
from PRESENT to RENDER_TARGET and back, then submits on the exact witnessed queue.
It waits only when reusing a busy slot, for at most 500 ms; it no longer skips
draws merely because the previous submission is pending. After a timeout it skips
overlay frames, checks without waiting and draws again when the GPU catches up.
Only after 30 seconds without progress does it switch off and retain its own
in-flight GPU allocations. The borrowed swap-chain
interfaces and back buffer are released before the native Present call, including
on draw exceptions. No chain or back-buffer ComPtr persists between Presents.
Resize waits for submitted work before dropping overlay GPU state and rebuilding
lazily; even on timeout or cleanup failure it switches drawing off and **still
calls native ResizeBuffers/1 with the original arguments and returns its result**.
Only overlay-owned command/upload/font/descriptor allocations may be retained
when their fence cannot complete, never a game chain or buffer. This cannot
guarantee GPU recovery following an actual timeout. Nonblocking `DXGI_PRESENT_DO_NOT_WAIT` while drawing
refuses instead of intermittently omitting the UI. After a device removal/reset the
menu closes, the overlay drops its GPU state, logs the reason and shows `paused` in
its status. It draws again when the game creates a new swap chain. The detached
backend creates its own device again, with growing pauses while that fails. It
switches off after five losses without a stable minute in between.

Creation inspection replaces the previous record for the same HWND (or reused
interface address), discards its readiness/queue association and retires its
GPU state. Rendering pauses while new creation metadata is pending. The new
chain needs its own successful Present before drawing; old identities are never
dereferenced or rendered from a background callback. When the game closes its
window and opens another, both backends follow it: input moves over once the old
window is gone, and until then the log says that the overlay is waiting. No swap-chain Release hook is
needed to clear references: none persist. The direct queue/device remain owned
while needed for submissions; native D3D12 queues/devices are parent objects,
not swap-chain/back-buffer owners. They are dropped on normal retirement.
D3D12 command lists do not AddRef
referenced resources ([Microsoft lifetime contract](https://learn.microsoft.com/en-us/windows/win32/direct3d12/recording-command-lists-and-bundles#reference-counting)).
This removes the overlay's contribution to the old-chain reference problem in
[CreateSwapChainForHwnd](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgifactory2-createswapchainforhwnd);
it is not proof that the reported crashes followed that chain of events.

The pinned DX12 backend is compiled through a local wrapper: backend assertions
throw caught exceptions and its otherwise infinite font-upload wait is bounded
to 500 ms. A failed/timed-out upload retains its temporary resources for process
lifetime. This trades a bounded initialization leak for avoiding unsafe GPU
cleanup. The wrapper also refuses the unused secondary-viewport factory call,
removing its eager DXGI import from the plugin. Only the existing game window is
supported. The fetched upstream sources and their licence headers stay untouched.

Single-sample RGBA8/BGRA8 SDR swap chains render ImGui directly onto the back buffer.
For HDR scRGB (`DXGI_FORMAT_R16G16B16A16_FLOAT`), HDR10 PQ (`DXGI_FORMAT_R10G10B10A2_UNORM`
with `DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020`), and 10-bit SDR (`DXGI_FORMAT_R10G10B10A2_UNORM`),
ImGui renders into an internal `R8G8B8A8_UNORM` target and composites onto the swap chain using
linear scRGB or BT.2020 PQ conversion scaled by `[Overlay] HdrPaperWhiteNits` (default `200`).
HDR compositing and frame-generation combinations (AMD FSR and NVIDIA
Streamline/DLSS Frame Generation) remain experimental. Any other unsupported
format or color space still refuses cleanly with a log line. ResizeBuffers1 presentation-queue
changes also disable drawing.
Proxy Present implementations use the same normal drawing fallback. When a
wrapper DLL such as NVIDIA Streamline (`sl.interposer.dll`, which the game loads
for DLSS) also implements a method the overlay already hooked in `dxgi.dll`,
the overlay keeps the `dxgi.dll` hook and logs the wrapper's name once. If no
swap-chain creation or successful Present reaches the hooks, discovery times out and
switches the overlay off. Any other second implementation refuses with
`off: multiple DXGI/DX12 method implementations (<first module> and <second module>)`.

## Frame generation and diagnostics

**Loaded frame-generation DLLs never disable rendering or trigger the warning.**
Crimson Desert can load its AMD provider with frame generation off. Module names
are diagnostic information only. The standalone renderer observes two signals:

- An optional shared observer uses existing ID 76 (`FrameGeneration::Configure_Call`)
  read-only to verify the six original `FF 15` call bytes and resolve the `ffxConfigure`
  import target, without placing any hook on ID 76 itself. A CDAL entry mid hook
  (owner `BSX.Overlay`, priority 0) at `ffxConfigure` checks the caller return address
  at `[rsp]` against `ID 76 + 6` to bind the game's FFX context, and a shared CDAL
  function hook at `ffxConfigure` (owner `BSX.Overlay`, priority `-1000`) observes
  successful enable **and disable** configure calls for that context while staying
  behind default priority-0 detours so other mods keep the game return address
  ([PF-167](../../docs/pitfalls/README.md#pf-167-midhook-on-a-call-site-and-earlier-chain-hooks-changed-callee-return-addresses)). Every configure call
  forwards unchanged, exactly once; failures preserve the previous state.
  The observer requires stored ID 76, an exact database match and the original `FF 15` call witness. The build label is not an allowlist. Missing IDs, a scan-only
  build, unreadable descriptors or hook conflicts leave normal rendering enabled.
  Installation runs after creation/FRAME/Present readiness on the discovery worker;
  its own setup faults leave the normal rendering fallback available.
- A sustained outer Present rate of at least `1.5x` per game FRAME over at least
  32 FRAMEs on the **selected chain** is additional evidence (avoiding false
  positives from minor asynchronous present/FRAME pacing jitter). Nested
  Present1/Present, test calls, occlusion, failed retries and other chains do not
  contribute. FRAME counts advance even when the renderer is busy and UI
  construction skips.

The state begins `unknown`, not `off`. A successful configure is a request seen
at our position in the shared chain, **not proof of the final provider state**:
another hook can pass a modified copy downstream. Diagnostics keep `ffx_request`
and `source` separate; `framegen_enabled` is inferred from these signals. A 1:1
application proxy can hide generated frames, and FRAME/Present scheduling can
affect the ratio. DLSS/XeSS currently have rate evidence only.

When evidence says on and the DX12 swap-chain backend is active, the overlay **continues normal rendering** and displays
`frame generation is on: overlay may flicker; turn it off to use the overlay`
inline on the header bar (without shifting the tab bar or layout vertically).
When the Detached DirectComposition backend is active, the warning banner is suppressed because DWM compositing does not flicker under Frame Generation.
This fallback may still appear only on real frames. Turning FG off should retain
normal rendering even while its DLL stays loaded. No game settings are changed.

**FFX UI composition is not enabled**, because replacing the provider's null
present callback without a verified composition/presentation queue contract would
interfere with the SDK's scene/UI composition ([AMD swap-chain integration](https://gpuopen.com/manuals/fsr_sdk/techniques/frame-interpolation-swap-chain/#ui-composition)).
See [third-party notices](../../THIRD_PARTY_NOTICES.md).

With `[Overlay] Debug=1`, `Overlay Debug: create forwarded` records a
swap-chain creation call returning through a hook. Check its `hr` for failure.
Look for `Overlay Debug: captured swap` after a later `FRAME` to confirm queue
inspection and `DX12 discovery complete` to confirm readiness. A wrapper name
such as `sl.interposer.dll` alone cannot establish that creation reached the hook.

Standalone capture logs identify the observed swap pointer, COM identity,
queue, HWND, Present address and implementation module.
They also record the queue's ExecuteCommandLists address and full module path,
as a read-only observation, to distinguish Agility from system D3D12Core.
While hooked Presents continue, once per second it logs the actual interval and:

- Per observed swap pointer: `presents`, `nested`, `accepted`,
  `presents_per_FRAME`, `drawn`, last `back_buffer`, and `gpu_waits`. `presents`
  includes test/nonblocking calls; `accepted` counts successful outer non-test
  calls. At most 16 pointers are retained. A zero FRAME denominator reports 0.000
  and cannot infer FG; check `game_frames` alongside the ratio.
- `framegen_enabled=unknown/off/on`, `source=none/configure-request/present-rate`
  (or both), `ffx_request`, `provider_loaded`, and
  `path=standalone/standalone-warning`. Loaded providers do not select the path.
- `game_frames` for the interval, `rate_presents`/`rate_frames` for the last
  completed selected-chain sample; cumulative `configure_calls`,
  `configure_failed` and `configure_rejected` (unrecognized descriptors).
- Global `input_received`, `input_forwarded` into ImGui, cumulative
  `input_overflows`, and `open`/`off`.
- `Overlay Debug input`: captured/selected swap HWND, attached/requested/pending
  observer HWND, foreground HWND, attached-thread and foreground-thread focus
  HWNDs, their thread IDs, cached focus flag and raw keyboard registration
  target/flags/count/error (at most 32 registrations inspected, never changed).
- `Overlay Debug keys`: cumulative messages, keys before focus filtering, keys
  sent to the shared observer, focus-dropped keys, raw/keyboard raw messages,
  focus changes and consumed messages. It includes last message/VK/modifiers,
  delivered KEY/reset counts and toggle matches/ignored matches. These counters
  start at the first diagnostic snapshot and work before the first UI open.
  Virtual key numbers are logged; text characters and console contents are not.
- `Overlay Debug lifetime`: creation/failure/replacement/resize/cleanup counts,
  last HRESULTs, selected identity, owned queue count and abandoned GPU state.
  Create and resize calls also log their native HRESULT/thread; creation logs
  HWND/output-slot and inspection logs the chain token/queue. The zero retained
  chain/buffer fields describe ownership between calls, not GPU completion.

The appended private window-input snapshot needs the matching updated BSX
loader. Older loaders keep the existing input-filter prefix working but log
`shared window snapshot unavailable`. F10 uses the shared hotkey service.

Per-swap counts and `input_received`/`input_forwarded` reset each interval; the
shared-input, KEY/hotkey and lifetime counters are cumulative. `back_buffer=-1` means no buffer was drawn for that
pointer; after refusal the last sampled index is retained. Counters continue
after a refusal if Present hooks were installed. They cannot enumerate unseen
proxy objects, count unhooked methods, or report during a stopped Present loop.
ReShade owns its presentation/input path and does not expose these standalone
counters, including any frame-generation interaction.

## Input routing

The toggle in both standalone and ReShade uses `BSX.Hotkeys/1` with no modifiers;
there is no separate toggle poll or overlay WndProc subclass. The shared
[window observer](../EVENTS.md#key-events-and-hotkeys-api-3) queues key callbacks
onto FRAME. Conflicts log both owners and both fire. While closed, F10 also
reaches the game. Keys=0 or a missing service leaves the overlay off with status
`shared hotkeys unavailable`. Other passive key subscribers still observe input
while the overlay is open, including typing.

While standalone UI is editable and focused, its handler consumes keyboard/mouse
messages and raw-input dispatch, preserving foreground `DefWindowProc` cleanup
([Windows requirement](https://learn.microsoft.com/en-us/windows/win32/inputdev/wm-input)).
It copies keyboard/modifier state, UTF-16 `WM_CHAR`, Unicode messages, mouse
buttons/wheel and decoded raw mouse data into 512 fixed slots. Raw handles never
survive their message. A run of mouse moves shares one slot, so a fast mouse can't fill
the queue. FRAME drains the queue into ImGui; WndProc takes no renderer
mutex and does not call ImGui, Lua or GPU code. Overflow closes the UI and clears
queued/held input. Focus loss and close do the same. Lifecycle messages forward.

Raw relative/absolute mouse motion drives the visible ImGui software cursor,
bounded to the client area. Legacy cursor recentering is ignored after a raw
packet arrives. Legacy mouse buttons/wheel are used normally; raw edges are used
only when the existing registration specifies `RIDEV_NOLEGACY`, avoiding doubled
clicks/scrolling. There is no raw-input registration or raw-keyboard translation;
keyboard/text uses window messages. FRAME supplies current client dimensions,
positive elapsed time and queued input before each ImGui NewFrame. The initialized
Win32 backend retains platform/IME services with coordinated cursor ownership so no duplicate OS/software cursor appears while the overlay is open, leaving hardware/OS cursor position and clipping intact on close.

It does not block DirectInput, XInput, polling, already-held keys or the game's
own input layer. If a key or mouse button is down when the menu opens, the game
still gets its release, so the character stops when you let go. The menu does not pause the
game. The [input ownership research](../../docs/research/INPUT_SYSTEM.md#passive-hotkeys-and-menu-capture)
does not establish a safe gameplay-context lease or cached-action reset, so this
fix does not write `AcceptEvents` or use movement gates as universal capture.
Already-held actions, polled keys/controller input and passive hotkey callbacks
can still leak while typing. If another subclass consumes a message first, neither shared keys
nor the overlay see it. The disabled handler is a passthrough; the shared subclass
forwards through `DefSubclassProc`. The DLL and hook slots have process lifetime; no hot
DLL unload or teardown under loader lock is supported.

## ReShade and widget versioning

On the discovery worker, exported ReShade add-on functions are discovered by module
enumeration, including renamed ReShade DLLs. When API 17 and its official ImGui 19191 function table are available and
`Backend=reshade` (or `Backend=auto` falls back after detached initialization fails),
register the `reshade_overlay` callback and place **no BSX DX12 hooks**.
ReShade supplies its ImGui context, renderer and input blocking.
`ScopedReShadeTheme` applies the active BSX theme preset (full colors, rounding,
and padding) across the main window, floating HUD panels, and toasts, and maps
expanded theme targets `11..18` (`WindowBg`, `TitleBgActive`, `CheckMark`,
`SliderGrab`, `SliderGrabActive`, `Tab`, `TabHovered`, `TabSelected`).
F10/Insert uses the shared BSX hotkey service. Its focus/input behavior
belongs to ReShade. If add-on registration or the exact table is unavailable,
log detection and attempt the standalone CDAL hooks. ReShade loaded later is not
dynamically adopted; restart with a consistent load order.

In Edit mode, BSX uses the Windows or ReShade pointer when one is already
visible. Some ReShade versions expose a copy of the mouse settings. If a
request to show the pointer does not stick, BSX draws an outlined arrow over
the menu and logs `ReShade cursor fallback active` once in `BSX/bsx.log`.
The arrow disappears in Play mode or when you close the menu. If the window
stays visible in Play, press F10 to edit it and click **Pinned** to unpin it.
The next F10 closes the window.

The complete ImGui table comes from the pinned upstream header and is selected
by `IMGUI_VERSION_NUM`; mismatched layouts are never cast to the known version.
The local frozen `WidgetsV1` vocabulary (text, separator, header, input, button)
serves both paths. On the FRAME thread it builds a bounded widget-command
snapshot for ReShade; the callback only replays that snapshot and records input
for a later FRAME. Standalone builds ImGui draw data directly on FRAME. These
are internal tables for the first window, not a public third-party panel ABI.
There is no second ImGui context when ReShade is the selected backend.
