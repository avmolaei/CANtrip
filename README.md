# CANtrip

![CANtrip](app/resources/cantrip_source.png)

An open-source, free alternative to Vector CANalyzer for viewing CAN /
CAN-FD bus traffic on Windows, decoding it against DBC files, and graphing signals.

<p align="center"><img src="docs/images/hero.png" alt="CANtrip main window"></p>

**[Read the full documentation site here](https://avmolaei.github.io/CANtrip/)**


## Why CANtrip

A Vector CANalyzer license costs anywhere from a few thousand to tens of
thousands of euros, putting it out of reach for students, hobbyists, and
small teams. The free/open-source alternatives, meanwhile, tend to be
CLI-first tools that expect you to memorize a dozen flags just to open a
bus, and reward a typo with a cryptic error three layers removed from
what actually went wrong. CANtrip aims to sit in the middle: a GUI tool
that's simple to pick up, powerful, free to use, and licensed GPLv3.


## Prerequisites (Windows)

- [Wireshark](https://www.wireshark.org/) installed 
- A driver package for whichever CAN hardware you're using. If you don't have any and just want to try it out; CANtrip ships with a synthetic CAN source to test its features.


## What's new in 2.0 (Nagato)

Several buses in one window, per-bus DBC files, a gateway between buses and
UDS diagnostics. All of it has been tested in the field on PEAK and Vector
hardware.

2.1 adds a third kind of adapter: the samtec HS+ Interface, driven straight
over WinUSB. The box needs samtec's CAN-ISO9141-Tester firmware, installed
once with samtec's own tools; CANtrip itself loads no samtec software.

## Running CANtrip

Prebuilt binaries are also published under
[Releases](https://github.com/avmolaei/CANtrip/releases) if you'd rather skip
building from source. 
Install Wireshark, grab the zip, extract it anywhere and run `cantrip.exe`. Nothing has to be copied into Wireshark.

CANtrip's menu is a ribbon: each tab across the top shows a
different group of controls.

<p align="center"><img src="docs/images/ribbon-tabs.png" alt="CANtrip's ribbon tabs"></p>

1. Launch `build\app\Debug\cantrip.exe` (or `cantrip.exe` from a Release
   zip).

2. On the **Hardware** tab, pick a channel from the "Network Hardware"
   dropdown. No CAN hardware or vendor driver installed yet? Pick
   **"CANtrip synthetic test source (no hardware needed)"**. It's always
   listed and fakes traffic so you can try everything below without owning
   a single wire.

   <p align="center"><img src="docs/images/src.png" alt="Network hardware dropdown"></p>

3. Still on **Hardware**, click **CAN Controller...** to set the bitrate:
   classic `CAN` mode by default, or `ISO CAN FD`/`Expert CAN FD` for FD
   (synth source is CAN HS only). ISO mode computes real
   BRP/TSEG1/TSEG2/SJW register values live from a target bitrate and
   sample point; Expert mode lets you type those raw values directly.

   <p align="center">
     <img src="docs/images/baudrate.png" alt="Baudrate configuration" height="220">
     <img src="docs/images/expert.png" alt="Expert mode configuration" height="220">
   </p>

   Don't know the actual settings of your bus? Autodetect scans your
   selected network hardware for its bus config and applies it:

   <p align="center">
     <img src="docs/images/autodetect-checking.png" alt="Autodetect checking">
     <img src="docs/images/autodetect-result.png" alt="Autodetect result">
   </p>

4. On the **Home** tab, click **Start**. Frames stream into the table as
   they arrive; click the arrow next to a row to unfold it into its decoded
   signals (name, physical value, unit) via dbcppp. Switch between
   "Waterfall" (newest first) and "Periodic" (one row per ID) display from
   the same tab, and change the display rate in case of busy buses; click
   **Stop** to end the capture.

   <p align="center"><img src="docs/images/periodic.png" alt="Display mode and rate"></p>

5. On the **Analysis & Measurement** tab, click **Import DBC...** and load
   [`test/sample.dbc`](test/sample.dbc) - a small DBC whose four message IDs
   (`0x100`, `0x200`, `0x300`, `0x7E8`) deliberately match what the
   synthetic test source transmits, so you get fully decoded signals with
   zero hardware.

6. In this same tab, you can switch from the classic **CAN trace view** to
   a **graphical view**. Not much to explain, play around with it to get a
   hold of how it works:

   <p align="center"><img src="docs/images/graph-view.png" alt="CANtrip's multi-window graph view"></p>

7. Your environment is exactly how you like it and want to save it for
   later? Under the **Home** tab, press **Save Rune...**. Runes are
   CANtrip's configuration files - save and load them later so CANtrip
   remembers your bus configuration and graph layout.

   <p align="center"><img src="docs/images/rune.png" alt="Runes"></p>

8. Press Start once your environment is all set up and you'll see your
   frames, decoded signals, and any bus errors right in the trace view:

   <p align="center"><img src="docs/images/trace-view.png" alt="CANtrip trace view showing bus errors"></p>

## How it works

CANtrip does not reimplement CAN capture or low-level frame dissection.
Instead it reads the hardware and hands the frames to Wireshark's `tshark`,
talking to hardware through a vendor-neutral interface, **the AVlabs CAN
backend** ([`common/AVlabsCanBackend.h`](common/AVlabsCanBackend.h)) - one
bus to sniff them all, with `PeakBackend`/`VectorBackend` as the two
reference implementations today, and `SamtecBackend` for the samtec HS+
Interface.

**[Read the full Architecture guide](https://avmolaei.github.io/CANtrip/architecture/overview/)**
for the complete process diagram, the exact data flow from a bit on the
wire to a decoded signal on screen, and how Send Message works differently
per vendor under the hood.

## Building CANtrip

### Build process

```powershell
cmake -S . -B build -DCMAKE_PREFIX_PATH="G:\Qt\6.7.3\msvc2019_64"
cmake --build build --config Debug
```

This produces:
- `build\extcap\Debug\can2pcap.exe`
- `build\app\Debug\cantrip.exe`

### Optional: capturing from Wireshark itself

CANtrip does not need this. `can2pcap.exe` is the same capture code packaged
as a Wireshark [extcap](https://www.wireshark.org/docs/wsdg_html_chunked/ChCaptureExtcap.html),
for when you want your CAN adapter to show up in Wireshark's own interface
list. Copy it into Wireshark's personal extcap folder:

```powershell
copy build\extcap\Debug\can2pcap.exe "$env:APPDATA\Wireshark\extcap\"
```

`tshark -D` should then list a `can2pcap` interface.


## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for code conventions and
how to verify changes. See [RELEASING.md](RELEASING.md) for the version
naming scheme and how a release gets cut.

## License

GPL-3.0. See [LICENSE](LICENSE). CANtrip statically/dynamically links
[dbcppp](https://github.com/xR3b0rn/dbcppp) (MPL-2.0) and shells out to
Wireshark's `tshark` (GPL-2.0) as a separate process — see individual
project licenses for details.

Vector, CANalyzer, and CANoe are trademarks of Vector Informatik GmbH.
CANtrip is an independent, unaffiliated open-source project and is not
endorsed by or affiliated with Vector Informatik.

samtec and HS+ are trademarks of samtec automotive software & electronics
GmbH. CANtrip is not affiliated with samtec and ships no samtec software or
firmware.
