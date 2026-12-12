# Desktop validation

The reference build used Alpine 3.25.0 on x86_64 with GTK 4.24.2,
libadwaita 1.10.0, libsoup 3.6.6 and Clang 23. Both builds used
`-Os`, full LTO and no optional Qt or Vulkan benchmark scenes.

## Startup and idle use

These are medians of three launches per build in the same 512 MiB
container with swap disabled, on Xvfb with `GSK_RENDERER=cairo`. The
baseline was commit `01cb2837`. The new build skips GL and Vulkan
probing when Cairo is explicitly selected and `GDK_DISABLE` is unset.
Results depend on the machine, renderer and shared libraries in use.

| Metric | Baseline | UFlinux |
| --- | ---: | ---: |
| Window visible | 150 ms | 95 ms |
| Idle proportional set size | 91.5 MiB | 68.0 MiB |
| Idle resident set size | 114.5 MiB | 84.7 MiB |
| Idle CPU during sample | 0% | 0% |

Time from process launch to the first visible X11 window was sampled
with xdotool at roughly 10 ms intervals. After three seconds to settle,
CPU time was measured over three seconds using the process user and
system ticks. No ticks were recorded at the median. Memory came from
`/proc/PID/smaps_rollup`. No out-of-memory events were recorded.

A separate check polled the overview rows with XGetImage every 5 ms
until they matched a settled display. Three launches took 141, 145 and
145 ms. Across 12 sidebar clicks between Kernel Modules, Overview and
Memory Usage, the page title changed in 7–27 ms. This measures feedback
to the click. Individual hardware scans can take longer.

## Running the checks

Use a disposable system with the build installed under /usr. Install
Xvfb, xdotool, D-Bus, an icon theme, fonts, a C compiler and libsoup 3
development files. From the project root run

```sh
desktop-file-validate build/org.uflinux.SystemInformation.desktop
appstreamcli validate --no-net build/org.uflinux.SystemInformation.metainfo.xml
Xvfb :91 -screen 0 1280x800x24 &
display_pid=$!
DISPLAY=:91 dbus-run-session -- sh tests/smoke.sh
kill "$display_pid"
```

The smoke test uses a temporary configuration directory. It exercises
the three CLI report formats, the retired upload option, table search,
page changes, benchmark browsing, Run and Stop, the report picker and
the narrow layout. It uses default scaling and a private X display.
The download test intercepts libsoup calls, checks the request method
and URL, serves local data, and verifies that a malformed comparison
response leaves the previous cache intact.

Additional manual checks covered a completed CPU Fibonacci run, a Czech
HTML export, narrow and wide layouts on X11, and the dark overview
under headless labwc on Wayland. The UFlinux APKBUILD build, check and
package functions were run on the local source tree. AppStream accepts
the metadata with a pedantic note about capital letters in the app ID.

The container limit covers the test processes. A full UFlinux desktop
in a low-memory VM, accelerated rendering, other CPU architectures,
live server responses and publishing a signed package remain untested.
