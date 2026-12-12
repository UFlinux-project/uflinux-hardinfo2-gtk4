# UFlinux System Information

A lightweight system information and benchmarking utility for UFlinux, based on
[HardInfo2](https://github.com/hardinfo2/hardinfo2). The command is still
`hardinfo2`. Settings and downloaded databases stay in `$XDG_CONFIG_HOME/hardinfo2`.

## Desktop

The overview shows the machine's processor, memory, graphics, storage, OS and
kernel. Use **Ctrl+K** to find a page, **F9** to toggle the sidebar, **Ctrl+F**
to find text in a table, **Ctrl+Shift+C** to copy, **Ctrl+R** to refresh and
**Ctrl+S** to export selected sections. The sidebar overlays the page on
narrow windows. Rows and graphs follow the system appearance.

Choose **Run Benchmark** to start a test. Browsing, refreshing and exporting
in the GUI use existing results. The command line retains its previous local
benchmark behavior. Use `hardinfo2 -r -s` for a report without benchmarks,
`hardinfo2 -b 'CPU Fibonacci'` for a single test and `hardinfo2 --help` for
all options.

## Data and privacy

Hardware data and benchmark results stay local. **Download Data** fetches
reference files from api.hardinfo2.org over HTTPS. Downloads can include the
software version, release flag and requested result count.
The service sees the connection IP address. Downloads omit CPU, machine and
user identifiers. Startup downloads are off by default and respect existing
preferences. Automatic downloads reuse cached files for 24 hours. The legacy `--user-note` option prints a warning and ignores its
argument. Exported reports can contain personal details. Review them before sharing.

## Building

Use the GNOME 51 development libraries (GTK ≥ 4.24 and libadwaita ≥ 1.10), a C11
compiler, CMake, gettext, GLib, JSON-GLib, libsoup 3, Cairo, X11 headers and zlib.
The GTK X11 backend is optional. The UFlinux package disables optional Qt and
Vulkan benchmark scenes. To build the same feature set on Alpine 3.25 run

```sh
apk add build-base cmake samurai gettext-dev pkgconf gtk4.0-dev libadwaita-dev \
    json-glib-dev libsoup3-dev libx11-dev lm-sensors-dev linux-headers zlib-dev \
    desktop-file-utils appstream appstream-glib adwaita-icon-theme
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DHARDINFO2_QT5=0 -DHARDINFO2_QT6=0 -DHARDINFO2_VK=0
cmake --build build
DESTDIR="$PWD/stage" cmake --install build
```

The executable loads its modules and resources under /usr. Install the package
or test in a disposable container using `cmake --install build`.
See [validation](docs/validation.md) for measurements and test commands.

## Optional system tools

Hardware detection uses dmidecode, udisks2, lm-sensors, mesa-utils, xrandr
and xdpyinfo when available. Additional data may come from fwupd, apcupsd,
FreeIPMI and wtmpdb. The optional service uses gawk and loads kernel modules
to read memory module information. Some benchmarks require sysbench or iperf3.

## License

HardInfo2 is licensed under the GPL version 2 or later. Some components use
the LGPL 2.1 or later or the GPL 3 or later. See the [license files](tools/LICENSES)
and the [upstream licensing discussion](https://github.com/hardinfo2/hardinfo2/issues/530).
