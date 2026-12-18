# mmallocate

external overlay base for rust with imgui + directx 11. aimbot, esp, world features, config system. uses syscall-based memory reading and class name caching for performance.

made for learning and reference. if you're trying to understand how external overlays, game memory reading, or imgui rendering works, this is a decent starting point.

<details open>
<summary>preview</summary>

![preview](media/preview.gif)
![ui](media/ui.jpg)
![esp](media/esp.jpg)

</details>

## features

- **aimbot** - smoothing, fov circle, bone selection, prediction, recoil control, visible-only targeting
- **esp** - box, name, health bar, health text, distance, skeleton, configurable colors
- **world esp** - ore nodes, collectibles (hemp, food, components), stash/tc detection
- **transparent overlay** - fullscreen borderless window with per-pixel alpha, click-through when menu is closed
- **toggle with insert** - press INSERT to open/close the menu
- **tabbed menu** - 4 tabs (aim, visuals, world, settings) with standard imgui widgets
- **config system** - save/load multiple configs as .ini files on desktop
- **frame limiter** - configurable fps cap with high-precision spin wait
- **entity caching** - class name cache and batch memory reads for minimal overhead
- **syscall rpm** - uses direct syscalls for memory reading
- **stream-proof** - overlay hidden from screen capture by default
- **capture mode** - toggle to make overlay visible for recording

## how to use

1. grab `mmallocate.exe` from [releases](../../releases)
2. open rust and join a server
3. run `mmallocate.exe`
4. press INSERT to toggle the menu

or build it yourself:

1. open `mmallocate.sln` in visual studio 2022+
2. set to Release x64
3. build - output is `build/mmallocate.exe`

## project structure

```
src/
  app/
    main.cpp              - entry point, process attach, main loop
  core/
    rax.asm               - syscall stubs
  features/
    aim.cpp/.h            - aimbot logic and targeting
    cache.cpp             - entity scanning, class caching, batch reads
    visuals/
      box.h               - esp box rendering
      health.h            - health bar drawing
      name.h              - name/distance text rendering
      skeleton.h          - skeleton esp
  menu/
    menu.h                - imgui menu, all tabs and settings
    theme.h               - dark theme colors
    components.h          - drawing helpers
    resources/            - embedded fonts and textures
    imgui/                - dear imgui source (core + backends + freetype)
  overlay/
    overlay.cpp/.h        - dx11 device, swap chain, frame limiter
  sdk/
    offsets.h             - game offsets
    structs.h             - game structures
```

## disclaimer

this is for educational and research purposes only. use at your own risk.
