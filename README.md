# Vyra

An external overlay client for Minecraft (Lunar Client) built with C++, Direct2D, and JNI.

Injects a DLL into the game process, attaches to the JVM, and renders an overlay window on top of Minecraft.

## Features

- Coordinate display (XYZ, pitch, yaw, facing direction)
- Box ESP (players, hostile mobs, passive mobs)
  - Configurable range, color, health bars, name tags, distance
- Click GUI with categories, toggles, sliders, and color pickers
- Toggle GUI with backtick (`), unload with END

## Building

Requires MSYS2 MinGW64 with g++ installed.

```
build.bat
```

Produces `inject.exe` and `overlay.dll`.

## Usage

1. Open Lunar Client and load into a world
2. Run `inject.exe` as Administrator
3. Press backtick (`) to open/close the GUI
4. Press END to unload the overlay

## Project Structure

```
src/
  main.cpp          DLL entry point
  injector.cpp      Standalone injector (CreateRemoteThread + LoadLibrary)
  overlay.cpp       Window creation, D2D rendering loop, input handling
  overlay.h
  java_bridge.cpp   JNI attachment and coordinate reading
  java_bridge.h
  gui.cpp           Click GUI (modules, settings, categories)
  gui.h
  esp.cpp           Entity ESP (JNI entity iteration, projection, rendering)
  esp.h
include/
  jni.h             JNI headers
  jni_md.h
build.bat           Build script
```

## Known Bugs

- Box ESP boxes occasionally render at wrong positions when the player
  turns quickly. The WorldToScreen projection uses a custom matrix that
  does not account for Minecraft's interpolated camera position between
  ticks, only the raw entity coordinates.
- FOV is hardcoded to 70. Changing FOV in-game causes ESP boxes to
  drift off their targets. The actual FOV is never read from the JVM.
- Yaw field lookup is fragile. It tries multiple obfuscated field names
  and falls back to reflection. On some Lunar Client versions none of
  the candidates match, resulting in yaw always reading 0.
- Placeholder modules (Kill Aura, Speed, No Fall) are listed in the GUI
  but do nothing.
- The overlay occasionally fails to track the Minecraft window position
  after alt-tabbing, leaving the HUD offset by the title bar height.

## Code Quality Issues

- `java_bridge.cpp` and `esp.cpp` both independently attach to the JVM,
  build their own class/method caches, and maintain separate static
  state. Nearly all of the JNI setup code is duplicated between the two
  files.
- JNI local references leak in `GetRenderThreadClassLoader`. The map,
  keyset, thread array, and several class refs are never released.
- Global JNI refs (`s_entityClass`, `s_livingEntityClass`,
  `s_playerEntityClass`, `s_monsterClass`, `s_animalClass`,
  `s_classLoader`, `s_mcClass`) are created in `esp.cpp` but never
  freed on shutdown.
- The ESP log file (`s_log` in `esp.cpp`) is opened but never closed.
- All 13 D2D brushes in `Gui_Render` are created and destroyed every
  single frame. The code has a comment acknowledging this.
- A new health bar brush is created inside the ESP render loop for every
  entity, every frame.
- The ESP text font is allocated once but never released.
- `FindModule` does a linear scan with string comparison on every call.
  It is called multiple times per frame from both the GUI and ESP
  renderer.
- Entity data is shared between the JNI read thread and the render
  thread with no mutex or synchronization. This is a data race.
- Log file paths are hardcoded to `D:\Vyra\Vyra\`.
- Frame pacing uses `Sleep(16)` which does not account for actual render
  time and is subject to Windows timer resolution (~15.6ms granularity).
- The injector uses the most basic injection technique
  (CreateRemoteThread + LoadLibraryA).
- `mbstowcs` is used without guaranteeing null termination on
  truncation.
- The entity vector is cleared and rebuilt via `push_back` every update
  cycle, repeatedly allocating and freeing memory.
