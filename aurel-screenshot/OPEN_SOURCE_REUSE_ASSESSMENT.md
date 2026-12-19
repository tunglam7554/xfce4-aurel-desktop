# Screenshot engine reuse assessment

**Status:** investigation complete. The initial implementation now launches directly into a GTK capture toolbar and uses the extracted upstream X11 capture path; this document records the evaluation that informed it.

**Scope:** upstream source organization, capture functionality, dependencies, licenses, and fit for a GTK based Aurel application. The Aurel screenshot directory was empty during the review, so the initial scaffold establishes a Meson build and GPL-2.0-or-later licensing for its imported XFCE-derived code.

## Recommendation

Use **xfce4-screenshooter as the primary implementation reference and source of reusable code**. Extract and adapt its capture path, keeping the imported files and their copyright notices identifiable. The current upstream tree splits the X11 path across `lib/screenshooter-capture-x11.c`, `lib/screenshooter-select-x11.c`, and `lib/screenshooter-utils-x11.c`; active-window and pixel acquisition helpers are in the last of those. These are not a standalone library as checked in: the capture and selection modules use GTK/GDK and XFCE helper functions. Extract this narrow X11 path and only the compatibility helpers it needs into an Aurel backend module, without taking the Screenshooter application structs or unrelated utilities.

Do not fork the whole app. Do not invoke any screenshot application as the backend. Do not use Flameshot or Ksnip implementation code in the initial backend: both use Qt, and their capture classes are coupled to Qt UI or application frameworks. Use them as architecture and edge-case references. For X11 capture, build on XFCE's proven GTK/GDK code; for a future Wayland implementation, add an XDG Desktop Portal backend behind the same Aurel interface.

Before distributing copied XFCE code, confirm the intended Aurel license. xfce4-screenshooter source is GPL-2.0-or-later, so distributing a derivative that contains its code brings corresponding GPL obligations. The screenshot repo currently has no license file.

## Architecture comparison

| Project | Organization | Capture architecture and useful lessons | Fit for Aurel |
| --- | --- | --- | --- |
| **xfce4-screenshooter** | C, GTK/GDK, Meson. Capture/utilities are under `lib/`; command-line application is under `src/`; panel integration is under `panel-plugin/`. Current upstream also separates tests and Wayland protocols. | `screenshooter-capture.c` implements screen/window capture and interactive rectangle selection; utility functions include active-window lookup, monitor geometry and clipboard handoff. Current upstream supports delay, cursor, image saving/copying, multi-monitor handling and Wayland work. The capture file mixes GTK selection UI and capture operations, so extract its capture logic selectively. | **Best source candidate:** same language/toolkit family and XFCE target. It still needs a thin port because capture code is not an independently packaged library. |
| **Flameshot** | C++/Qt 6, CMake. A CLI/GUI application delegates screenshot acquisition to `src/utils/screengrabber.*`; interactive selection and annotation are centered on `src/widgets/capture/capturewidget.*`. It supports a portal path plus a legacy X11 path. | Modern portal fallback behavior, monitor selection/cropping, screen geometry, and high-level capture flow are useful design references. Screen grabbing uses Qt (`QScreen`/`QPixmap`) and is entangled with `QGuiApplication`, configuration, D-Bus, and UI. Selection widget is a large annotation/editor component. | Reference only. Reusing capture source would add a Qt dependency and bring app-specific code and additional license notices without a clear advantage over XFCE. |
| **Ksnip** | C++/Qt, CMake. Capture code is under `src/backend/imageGrabber/`, with platform-specific grabbers and wrappers; UI selection lives under `src/gui/snippingArea/`. | Its `IImageGrabber`/factory and platform split are useful examples of a backend boundary. X11 grabber code includes `BaseX11ImageGrabber`, `X11Wrapper`, and X11 selection-area components; broader features include delays, cursor options, window/monitor capture, and portals. | Reference only. It has the same toolkit mismatch; also avoid importing kImageAnnotator/kColorPicker or the application’s broader backend/UI graph. Audit licenses per selected file: the top-level license and source headers have differed across project history. |

## XFCE reusable source inventory

The following is an initial extraction map, not a claim that these files can be copied as-is and linked independently.

| Upstream path | Reuse value | Boundaries and dependencies |
| --- | --- | --- |
| [`lib/screenshooter-capture-x11.c`](https://github.com/xfce-mirror/xfce4-screenshooter/blob/master/lib/screenshooter-capture-x11.c) and `.h` | Primary implementation for full screen, active window, rectangle capture, cursor composition, and optional window borders. | GTK/GDK and GdkPixbuf; uses X11, X Shape and Cairo-Xlib, plus helpers and capture mode constants. It does not own the UI controls or post-capture actions. |
| [`lib/screenshooter-select-x11.c`](https://github.com/xfce-mirror/xfce4-screenshooter/blob/master/lib/screenshooter-select-x11.c) and `.h` | Mature GTK/X11 region selection overlay, including Escape cancel and selection movement. | This is UI code, coupled to XFCE diagnostics and screen geometry helpers. Keep the upstream attribution and adapt the helper boundary rather than importing application dialogs. |
| [`lib/screenshooter-utils-x11.c`](https://github.com/xfce-mirror/xfce4-screenshooter/blob/master/lib/screenshooter-utils-x11.c) and `.h` | Active-window lookup via `_NET_ACTIVE_WINDOW`, X11-aware GdkPixbuf acquisition, and monitor geometry. | Uses Xlib/GDK-X11 and XFCE frame/screen helpers. EWMH active-window lookup requires a supporting window manager. |
| `lib/screenshooter-capture.c`, `lib/screenshooter-capture.h` | Dispatcher shared by the application's X11 and Wayland paths. | It brings backend selection and application mode constants; Aurel's dispatcher should be application-owned. |
| [`lib/screenshooter-utils.c`](https://github.com/xfce-mirror/xfce4-screenshooter/blob/master/lib/screenshooter-utils.c) and `.h` | Clipboard helper uses `GtkClipboard` and `GdkPixbuf`; image utilities can inform output handling. | This is a broad application utility bucket. Do not import wholesale; clipboard and file helpers belong outside the capture backend. |
| `lib/screenshooter-dialogs.c` and `.h` | Reference for Screenshooter's configuration and save/action dialogs only. | UI and preference behavior are application-specific; do not reuse for Aurel capture UI. |
| `lib/screenshooter-actions.*`, `lib/screenshooter-job.*`, `lib/screenshooter-job-callbacks.*`, `lib/screenshooter-simple-job.*` | May inform post-capture action patterns. | Saving, uploading, custom actions, notification and job orchestration are outside the low-level capture engine. Rewrite for Aurel if needed. |
| `src/main.c`, `panel-plugin/screenshooter-plugin.c` | Useful only to understand how the standalone UI and panel entry point invoke the library. | Do not reuse; these implement legacy app and panel integration. |
| `test/` | Tests are useful as behavioral references for upstream edge cases. | Port only appropriate tests into Aurel's own build when test work is requested. |

### XFCE capture coverage and known coupling

- **X11 screen capture:** root/window capture, pixel conversion, and decorations are implemented in `screenshooter-capture-x11.c`, with GDK/X11 image acquisition in the X11 utility module.
- **Active window:** helper in `screenshooter-utils-x11.c`; it uses `_NET_ACTIVE_WINDOW` and GDK's X11 bridge. It is X11-only and window-manager-dependent.
- **Region:** X11 selector is a separate `screenshooter-select-x11.c` GTK component. Keeping selection as a distinct backend/UI action is appropriate.
- **Multiple monitors:** current code includes monitor/screen geometry handling. Preserve offset, scale-factor, and negative-origin behavior during extraction; test mixed-DPI and non-primary monitors later.
- **Delay:** capture code supports delay before acquisition, including delayed region acquisition. Prefer handling countdown in a coordinator/request layer so capture backend APIs remain cancellable and testable.
- **Cursor:** capture path includes cursor compositing and can use XFixes (optional build dependency); retain upstream behavior and preserve the user's cursor option.
- **Clipboard and image handling:** clipboard uses GTK's clipboard API; image values are `GdkPixbuf`; image saving/format selection and actions are in utility/action code. Keep these as Aurel output handling, not X11 backend internals.

## Dependencies and licenses

| Project/code | License | Relevant dependency footprint |
| --- | --- | --- |
| xfce4-screenshooter source (`lib/`, `src/`, `panel-plugin/`) | **GPL-2.0-or-later**. Keep upstream copyright notices and the license text/attribution with copied code; record local modifications. | GTK 3, GLib/GObject, GDK/GdkPixbuf, X11 and X extensions on X11 builds. The full application adds Xfce libraries (`libxfce4ui`, `libxfce4util`, `exo`, `xfconf`), panel integration, and newer optional Wayland/layer-shell dependencies. Aurel should not inherit those full-app requirements if only the capture subset is extracted. |
| Flameshot main code | GPLv3+ as stated by the project; the repository also notes separately licensed icons and code derived from other projects. | Qt 6, CMake, Qt DBus on Linux/portal paths, plus optional KDE/portal-related dependencies. This is a material toolkit mismatch for GTK Aurel. |
| Ksnip | Current repository license file identifies GPLv3; source files and historical versions can carry different notices (for example GPL-2-or-later headers). Check every candidate file and bundled dependency before any reuse. `kImageAnnotator` is a separate project with its own licensing. | Qt 5 or 6, CMake, kImageAnnotator and kColorPicker, with X11/Wayland platform-specific pieces. This is also a material toolkit mismatch. |

Exact link flags should be established from the selected XFCE source revision and Aurel build target during implementation; distro package dependency lists describe the complete application and should not be copied verbatim into Aurel's dependency declaration.

## Proposed Aurel backend boundary

Define an Aurel-owned capture interface around request/result data, not `GdkWindow`, GTK widgets, or XFCE structs. One suitable C/GLib shape is:

```c
typedef enum {
    AUREL_CAPTURE_SCREEN,
    AUREL_CAPTURE_MONITOR,
    AUREL_CAPTURE_ACTIVE_WINDOW,
    AUREL_CAPTURE_RECTANGLE,
    AUREL_CAPTURE_INTERACTIVE_REGION
} AurelCaptureMode;

typedef struct {
    AurelCaptureMode mode;
    int monitor_index;
    GdkRectangle rectangle; /* used for AUREL_CAPTURE_RECTANGLE */
    gboolean include_cursor;
} AurelCaptureRequest;

/* Asynchronous backend methods return a GdkPixbuf. */
```

Use a `GInterface` or a small opaque vtable with asynchronous `capture_async()` / `capture_finish()` methods and `GCancellable`. A coordinator owns delay and user interaction. `X11CaptureBackend` handles X11 capture and active-window detection; an Aurel GTK region selector produces the rectangle; `PortalCaptureBackend` can later implement the same request/result contract with `GDBus` and portal-returned image data. Portal capability checks must be explicit because the portal may own the selection interaction and may not support active-window capture.

Initial supported operations should report capabilities rather than silently pretending all modes work on every display. On X11, deliver GdkPixbuf output. On a future Wayland display, choose the portal backend; do not try to reach around compositor restrictions with direct capture.

## Rewrite for Aurel

- Capture request/result data structures, backend selection, capability reporting, errors, async/cancel semantics, and lifecycle.
- Main window, hotkey and settings flows, region selector styling/input, save path and naming policy, clipboard handoff, and notifications.
- Image post-processing, export formats and privacy-sensitive output behavior.
- Portal backend and portal capability/error handling when added.
- Build files and runtime dependency declarations: use only the subset the extracted code needs, not all xfce4-screenshooter dependencies.

## Fork, extract, or wrap?

**Extract and adapt a small capture subset.** A fork retains the legacy CLI, dialogs, configuration, translations, upload actions, and panel plugin that Aurel does not need. A wrapper over the installed `xfce4-screenshooter` would violate the requirement that capture happen in-process and makes Aurel's behavior depend on an external application's availability. A clean-room backend would discard mature capture edge-case handling. The extraction is the middle path: preserve XFCE's proven capture logic and notices, then put an Aurel-owned interface around the ported code.

The region-selection overlay is the largest GTK-specific boundary inside the reusable capture file. Keep it as a separate Aurel UI component or port the selection-related portions with its attribution; keep the acquisition functions behind the backend API. Do not pull in the rest of `lib/` merely to avoid drawing a small adapter.

## Source references

- [xfce4-screenshooter upstream repository](https://gitlab.xfce.org/apps/xfce4-screenshooter) and [GitHub mirror](https://github.com/xfce-mirror/xfce4-screenshooter)
- [XFCE capture implementation](https://github.com/xfce-mirror/xfce4-screenshooter/blob/master/lib/screenshooter-capture.c), [capture header](https://github.com/xfce-mirror/xfce4-screenshooter/blob/master/lib/screenshooter-capture.h), and [utilities](https://github.com/xfce-mirror/xfce4-screenshooter/blob/master/lib/screenshooter-utils.c)
- [XFCE COPYING](https://github.com/xfce-mirror/xfce4-screenshooter/blob/master/COPYING) and [GPL-2.0-or-later package metadata](https://archlinux.org/packages/extra-testing/x86_64/xfce4-screenshooter/)
- [Flameshot repository and license notes](https://github.com/flameshot-org/flameshot), [developer docs](https://flameshot.org/docs/dev/), and [ScreenGrabber implementation](https://github.com/flameshot-org/flameshot/blob/master/src/utils/screengrabber.cpp)
- [Ksnip repository](https://github.com/ksnip/ksnip), [X11 image grabber](https://github.com/ksnip/ksnip/tree/master/src/backend/imageGrabber), and [license file](https://github.com/ksnip/ksnip/blob/master/LICENSE.txt)
- [XFCE package dependency metadata](https://packages.debian.org/en/sid/xfce/xfce4-screenshooter) and [build dependency list](https://packages.gentoo.org/packages/xfce-extra/xfce4-screenshooter/dependencies)
