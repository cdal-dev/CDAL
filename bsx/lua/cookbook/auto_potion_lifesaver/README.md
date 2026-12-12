# Auto-Eat & Food Lifesaver (`auto_potion_lifesaver`)

Choose a food or consumable from the bag. Request its use manually or automatically below your HP threshold, with optional fallback and a crimson low-HP border.

The panel counts accepted requests. It rechecks the chosen row in the live bag before sending a request. The HP estimate requires a later one-item decrease on the same stack and a positive HP change. Other healing or damage can affect this estimate. A missing stack, overlapping request or world change skips the sample.

## Requirements

- CDAL `0.8.0` and BSX / BSX Lua `0.4.0`
- `[Lua] ServerCommands=1` (for `game.request.use_item`)
- Script `changes` approval (via `Approve BSX scripts.cmd` or BSX Overlay `[Approve Changes & Reload]`)
- `[Overlay] Enabled=1` to configure settings in the **Auto-Eat & Food Lifesaver** panel (`F10`)
