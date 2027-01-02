# Draw your own 3D model in the game world

For C++ mods that draw a model of their own over the game's picture, such as a companion. BSX gives you the
camera, the ground and the state of the screen. CDAL gives you the direction of the sun. The drawing itself
stays yours.

You need the BSX headers `bsx/camera.h` and `bsx/world.h`. The code here is for a BSX plugin. A standalone
`.asi` calls `bsx_get_service` instead of `bsx->get_service` and gets its frames from
[`BSX.Events/1`](../../bsx/EVENTS.md#events-for-standalone-asi-mods).

## 1. Get the services when your plugin loads

```cpp
const auto* camera = static_cast<const bsx_camera_service_v1*>(bsx->get_service(BSX_CAMERA_SERVICE_V1));
if (camera && (camera->struct_size < offsetof(bsx_camera_service_v1, set_dof) || camera->api_version < 2)) camera = nullptr;

const auto* world = static_cast<const bsx_world_service_v1*>(bsx->get_service(BSX_WORLD_SERVICE_V1));
const bool can_raycast = BSX_WORLD_HAS(world, raycast);
const bool can_read_ui = BSX_WORLD_HAS(world, read_ui_state);
```

Asking at load matters: BSX places its hooks on the next frame, and only when somebody asked.

## 2. Use the game's camera matrices

```cpp
bsx_camera_view_v1 view{};
view.struct_size = sizeof view;
char err[256]{};
if (camera->get_view(camera->context, &view, err, sizeof err) != BSX_OK ||
    !(view.flags & BSX_CAMERA_VIEW_HAS_PROJ))
    return;  // no camera yet: draw nothing this frame
```

- `view.view` and `view.proj` belong to the same camera update. You can call `get_view` from your render thread.
- They are row-major, for row vectors: `clip = (x, y, z, 1) * view * proj`. In HLSL, declare them `row_major` and write
  `mul(mul(position, view), proj)`.
- With `BSX_CAMERA_VIEW_REVERSED_DEPTH`, 1 is the near plane and 0 is far away. The game's camera uses this,
  with no far plane. Clear your own depth buffer to 0 and compare with `GREATER`.
- World coordinates are large: 10 km from the origin, a `float` has steps of about 1 mm, and a model close to the camera
  shakes by a few pixels. Subtract the camera position from your model's position on the CPU, and send the shader
  small numbers and the rotation part of `view`.
- Two updates with the same `sequence` are the same camera. The picture you draw on can be from an earlier update than
  the newest matrices. If your model slides when the camera turns, keep the last few and try the one before.
- The projection has no sub-pixel jitter in it. If the renderer adds some for upscaling, BSX doesn't know it.

## 3. Light it from the sun or the moon

The game keeps both directions among its per-frame scene values. Read them on the game thread (`FRAME`):

```cpp
using namespace cdal::ids;
cdal::Feature sun{"My Mod", "Sun light"};
// Once, on your setup thread:
const bool sun_ready = sun.require({WorldSystem::sInstance, WorldSystem::RenderManager, RenderManager::SceneConstants,
                                    SceneConstants::SunDirection, SceneConstants::MoonDirection});

bool read(std::uintptr_t at, void* out, std::size_t size) {  // false instead of a crash
    SIZE_T done = 0;
    return at && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), out, size, &done) && done == size;
}

bool main_light(float to_light[3]) {
    std::uintptr_t world = 0, render = 0, scene = 0;
    float to_sun[3], to_moon[3];
    if (!read(cdal::address(WorldSystem::sInstance), &world, sizeof world) || !world ||
        !read(world + *cdal::value(WorldSystem::RenderManager), &render, sizeof render) || !render ||
        !read(render + *cdal::value(RenderManager::SceneConstants), &scene, sizeof scene) || !scene ||
        !read(scene + *cdal::value(SceneConstants::SunDirection), to_sun, sizeof to_sun) ||
        !read(scene + *cdal::value(SceneConstants::MoonDirection), to_moon, sizeof to_moon))
        return false;
    // The game's own choice: the sun while it is up or higher than the moon, else the moon.
    const bool use_sun = to_sun[1] > 0.0f || to_sun[1] > to_moon[1];
    std::memcpy(to_light, use_sun ? to_sun : to_moon, sizeof to_sun);
    return true;
}
```

The vector points from the world **to** the light, with Y up. The game keeps the sun and the moon apart and neither
value turns into the other at night, so your code picks one, as above. CDAL has no ID for the light's colour or strength.
Pick them from a table of your own: `to_light[1]` says how high the light stands, and `cloudiness` from
`snapshot_weather` in [`BSX.World/1`](../../bsx/README.md#world-reads-and-bsxworld1) says how grey the sky is.

## 4. Find the ground and what is in the way

`raycast` runs on the game thread only, after `WORLD_READY`. From another thread it returns `BSX_E_UNAVAILABLE`. Cast your
rays in `FRAME` and copy the results for your render thread:

```cpp
const float from[3] = {x, y + 1.0f, z}, to[3] = {x, y - 20.0f, z};
bsx_world_ray_hit_v1 ground{};
ground.struct_size = sizeof ground;
if (world->raycast(world->context, from, to, BSX_WORLD_RAY_LAYER_DEFAULT, &ground, err, sizeof err) == BSX_OK &&
    ground.hit) {
    // ground.position and ground.normal: put the round shadow here
}
```

For a shadow that falls on the model, cast a ray from its head, chest and feet towards the light. A hit means that part
is in the shade. The default layer hits the ground, rocks, houses and smaller objects. It leaves out characters and
foliage, so leaves cast no shadow in this test. Tree trunks do. A ray doesn't tell you which object it hit. Keep it to a few rays
per frame.

## 5. Hide it when the game hides its own things

`read_ui_state` works on any thread:

```cpp
bsx_world_ui_state_v1 ui{};
ui.struct_size = sizeof ui;
if (world->read_ui_state(world->context, &ui, err, sizeof err) == BSX_OK) {
    const bool hide = (ui.has_ui && ui.menu_open) || ui.in_movie || (ui.has_cutscene && ui.in_cutscene);
}
```

- Check the `has_` flag first. Without it, the value isn't known yet or can't be read on this game version.
- `menu_open` includes the map and the main menu. On the map, `world_map_open` and `main_menu_open`
  are both 1; on the other pages, such as the inventory, only `main_menu_open` is.
- `photo_mode` is on while the photo mode camera is in use: you may want your model to stay visible there.
- `hud_hidden` means the minimap and the health bar are both hidden. Opening the map or a menu doesn't set it, so
  check `menu_open` as well.

## What BSX doesn't offer

- **The game's depth buffer.** Your model is drawn over everything. Rays from the camera to the model tell you when it
  is behind something, but not which pixels.
- **The game's shadow map**, and shadows from your model on the world.
- **Adding a mesh to the game's own renderer.**
