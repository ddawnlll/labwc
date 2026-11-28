# Downstream animations

This patch uses labwc's existing wlroots scene and output frame path. It adds no runtime dependencies and does not run a timer or animation loop when there are no active fades.

## Configuration

Add the options you want to the existing `<core>` in `rc.xml`. Each is independent, accepts 0–1000 milliseconds, and defaults to 0 (off). These are the suggested settings:

```xml
<core>
  <openFadeMs>140</openFadeMs>
  <closeFadeMs>100</closeFadeMs>
  <minimizeFadeMs>150</minimizeFadeMs>
  <restoreFadeMs>150</restoreFadeMs>
  <workspaceFadeMs>160</workspaceFadeMs>
  <menuFadeMs>80</menuFadeMs>
  <popupFadeMs>80</popupFadeMs>
</core>
```

Window fades affect content, not server-side decorations. Close and minimize copy renderable buffers into a temporary, input-transparent scene; the window's normal focus, protocol and taskbar state change immediately. Explicitly synchronized windows and windows whose buffers are unavailable skip those snapshots. Restore reverses from the visible snapshot opacity when interrupted. A workspace switch hides the old workspace immediately and fades in ordinary views on the new one; dragged, omnipresent and fullscreen cases are excluded. Menus and supported popups animate only on opening. Fullscreen windows are not animated by the window effects. As on unmodified labwc, visible overlays can require compositing rather than scanout.

## Nested validation

The comparison used upstream `4d5f9cb8` and the downstream build with wlroots 0.20.2 on a 165 Hz Wayland parent, using its `wp_presentation` timestamps (nominal interval 6.061 ms). The workload exercised native Wayland and XWayland clients, GTK popups, Alt+Tab, a taskbar's foreign-toplevel minimize/restore/activate requests, repeated close/destroy, two nested outputs, and fullscreen Wayland and XCB Vulkan clients. The taskbar check used its protocol, not a panel GUI. Nested fullscreen, even with Vulkan, does **not** validate native DRM VRR or hardware direct scanout. No desktop logout, VT switch, or DRM mode change was made for these tests.

The installed binary passed a two-output screencopy check with windows on
both outputs, including rapid workspace reversals and closing both windows.

| Nested operation | Upstream presents | Patched presents | Patched one-refresh intervals |
| --- | ---: | ---: | ---: |
| Minimize | 2 | 27 | 26/26 |
| Restore | 2 | 27 | 26/26 |
| Workspace switch (two directions) | 2 each | 29 each | 56/56 |
| Compositor menu opening | 2 | 16 | 15/15 |
| Window closing | 1 | 19 | 18/18 |
| GTK window and popup fixture | 5 | 42 | 39/41 |
| Typed X11 override-redirect popup (separate run) | not sampled | 14 | 13/13 |
| Fullscreen Vulkan, Wayland / XCB | not sampled | 62 / 63 | 61/61 / 62/62 |

These are per-operation samples, not worst-case frame-time guarantees. An
interval counts as one refresh if it lies between 5.8 and 6.3 ms. The patched
compositor's RSS stayed at 143,628 KiB after warm-up and after each batch of
25 repeated map, minimize, restore and close/destroy cycles (100 total). A
separate instrumented build completed the same sequence with no ASan, UBSan
or LeakSanitizer reports. After the last operation, the nested output became
idle with no further frame requests during the quiet check.

With all seven durations explicitly set to 0, the same operation samples
through the native popup fixture matched the upstream presentation counts.

The paired, 120-second nested idle run started after a five-second settle
period, with no clients and all durations enabled in the patched compositor:

| Build | RSS, start and end | CPU | Parent frame requests / commits | Voluntary / involuntary context switches |
| --- | ---: | ---: | ---: | ---: |
| Upstream | 131,848 KiB | 0.0000% | 0 / 0 | 0 / 0 |
| Patched | 131,800 KiB | 0.0000% | 0 / 0 | 4 / 0 |

CPU is measured in process clock ticks; zero means no ticks recorded in that
interval. Context switches are a wakeup proxy, not attribution. The four
switches did not request a frame or commit a surface. A second 120-second
run with a headless backend and Pixman removed parent Wayland traffic. Both
processes then had zero clock ticks and zero context switches; steady RSS
was 43,196 KiB upstream and 43,228 KiB patched.

## Installation and rollback

Use a distinct executable or install prefix. This installation uses `~/.local/bin/labwc-animations` and leaves the packaged `/usr/bin/labwc` and the default session entry in place. There is no automatic session switch. To roll back, select the ordinary Labwc session at your next login, or launch `/usr/bin/labwc` from a text login instead of the patched command. To keep the patched binary but disable animations, remove the additions to `<core>` or set their values to `0`.

To preview the installed build without replacing your current session or
loading its autostart configuration:

```sh
WLR_BACKENDS=wayland WLR_WL_OUTPUTS=1 ~/.local/bin/labwc-animations \
  -C ~/.local/share/labwc-animations/example --socket labwc-animations-test
```
