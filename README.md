# ScopeBridge

ScopeBridge converts a CRC profile and GeoJSON video maps into a EuroScope package that uses Jurina's Renderer. The Windows release folder contains `ScopeBridge.exe`, the Qt runtime, a precompiled 32-bit `JurinasRenderer.dll`, TopSky files, and the example EuroScope symbology preset.

The desktop interface uses [Qlementine](https://github.com/oclero/qlementine) v1.4.2 (MIT license) with a bundled macOS-style dark theme. Text uses Segoe UI Variable (Windows 11), falling back to Segoe UI on Windows 10, rendered with DirectWrite. Paths, options and the window layout are remembered between sessions. The portable archive includes `QLEMENTINE-LICENSE.txt`; the Qt GUI is statically linked with Qlementine and still dynamically links to Qt.

ScopeBridge source is licensed under [GNU GPL version 3](LICENSE). The portable archive includes the license text; bundled Qt and TopSky files keep their own licenses. The renderer source lives in the sibling `plugin/` workspace, and the ScopeBridge-specific changes are in a [patch](renderer-world-polygons.patch).

## Use

1. Unzip the whole `ScopeBridge-Windows-x64.zip` archive and launch `ScopeBridge.exe` (keep `assets/`, the Qt DLLs and `platforms/` beside the executable).
2. Choose the CRC profiles folder (usually `%LOCALAPPDATA%/CRC/Profiles`) and the `VideoMaps` folder (the folder containing `ZME`, `ZOA`, etc., or an individual ARTCC map folder). CRC `ARTCCs/<id>.json` must be installed locally or alongside the selected data.
3. Click Scan. The list shows each valid JSON profile's `Name`, sorted alphabetically. Select one profile to preview its video maps and initial On/Off states (Ctrl+F jumps to the profile search). Choose a Sector files folder in the Sources group; the left panel also contains a scrollable `.sct` list, and the selected file is used as the base sector.
4. A selected Base Sector keeps navigation, airports, runways and other non-GEO sections. If no sector is selected, the output only contains basic `[INFO]`; CRC profiles/video maps alone cannot reconstruct runway/navigation records.
5. Click Generate Package (or double-click the profile), then open the output `.prf` in EuroScope. The selected list item determines which profile is converted; only one profile is generated per click.

ScopeBridge exports the first visible CRC display window saved in the profile (the `CRC:1` page). Within that window, it uses the tab identified by `SelectedDisplayId`; if no saved tab matches, it falls back to the first usable tab. Other CRC windows and tabs are not combined into the export. To export a different tab, select and save it in the CRC profile before generating again.

The output folder contains:

- `.prf` loading Jurina's Renderer, TopSky, EuroScope symbology, voice and profile settings;
- `.asr` with the display view and active renderer layers;
- `.sct` (the source base sector without obsolete `[GEO]` sections, or minimal `[INFO]`);
- `.ese` generated from the ARTCC position/frequency records;
- `Settings/Voice.txt`, `Settings/Profile.txt`, `Settings/Symbology.txt`;
- `Plugins/JurinasRenderer/{JurinasRenderer.dll,ground.json,style.json}` and `Plugins/TopSky/`.

The renderer displays each available video map in its layer panel with a readable English name. The profile's selected STARS maps or enabled ERAM filters start visible; all other available maps start hidden and can be enabled from the panel. If a saved STARS number no longer resolves, all available maps start hidden. GeoJSON line and polygon geometry (including filled polygons) is converted from longitude/latitude into the renderer's latitude/longitude format. The bundled renderer is built from the sibling `plugin/src/CANGroundRender.cpp` with world-layer polygon drawing enabled. `style.json` uses the source feature colors when provided and the ZME example's video color for uncolored features. CRC-only symbols and text cannot be recreated from these features. The TopSky visual theme comes from the ZME example; its Japan-specific airspace file is replaced with an empty placeholder so RJxx rules are not applied to another ARTCC. The symbology preset is likewise the ZME example's palette, not a CRC-specific export.

The renderer keeps the real radar background visible when you change layer opacity; the standalone opacity fix is in [`renderer-opacity.patch`](renderer-opacity.patch). The renderer panel includes a vertical scrollbar with up/down controls for long map lists.

## EuroScope → VRC

Switch to EuroScope → VRC with the segmented control in the top-right corner to convert an existing EuroScope sector into a VRC `.sct2`. Choose the `.sct` file (a `.ese` with the same name is picked up automatically) and an output folder, then click Convert. The output follows the layout of VRC sector files such as VATJPN's `Japan2504` package:

- `#define` colors are collected from anywhere in the file (including EuroScope's `[DEFINE]` block) and written at the top; numeric or standard color names used inline get their own `#define`, and undefined names are defined as white with a warning;
- `[GEO]` element names become `;` comments, `REGIONNAME` lines become comments, and region vertices are indented;
- fix, navaid and airport names used as coordinates are resolved, except in `[SID]`/`[STAR]` diagrams, which keep names as VRC does and use the 26-column name field;
- `[ARTCC*]` names have spaces replaced with `_` and EuroScope colors removed, since VRC colors boundaries itself;
- UTF-8 or legacy-code-page text is written as ASCII (`?` replaces non-ASCII characters in data; they are removed from comments).

From the `.ese` (each can be turned off): `[FREETEXT]` becomes `[LABELS]` using the `FREETEXT-C` color, `SECTORLINE`/`CIRCLE_SECTORLINE` become `[ARTCC LOW]` entries named `ESE_<id>`, and `[POSITIONS]` is written as a VRC `.pof` file. Lines that cannot be resolved are skipped and reported, along with the unresolved names. Source files are never changed.

Batch use: `ScopeBridge.exe --es-to-vrc <sector.sct> <output-directory> [sector.ese]`.

## EuroScope → vatSys

Switch to EuroScope → vatSys to turn one EuroScope FIR package (for example `ZSHA\ZSHA.sct` and `ZSHA.ese`) into a vatSys profile. Choosing the `.sct` fills in the `.ese`, a template profile from `Documents\vatSys Files\Profiles` whose `Profile.xml` Name matches the FIR code, and a new output folder `<FIR> FIR (ScopeBridge)` beside it. Only what the FIR package contains is converted; EuroScope plugins are not:

- `Airspace.xml`: fixes, VORs and NDBs (aliases with `/` or non-ASCII names are skipped), airports and runway thresholds, airways chained from the `[HIGH/LOW AIRWAY]` segments, and SIDs/STARs from the `.ese` `[SIDSSTARS]` with their runways;
- `Volumes.xml`: one volume per `.ese` `SECTOR`, its polygon chained from the `BORDER` sector lines (`CIRCLE_SECTORLINE` included) with the sector's altitude limits;
- `Sectors.xml`: one sector per `[POSITIONS]` entry, using the EuroScope ID as the vatSys sector name; the owner lists decide each sector's volumes and `ResponsibleSectors`. Sectors outside the FIR are kept only when they own a volume, for hand-offs;
- `Positions.xml`: an ASD display for each CTR, APP and TWR position of the FIR, centred on the area it covers;
- `Maps/`: CTR/APP/TWR/neighbour boundaries, airways, waypoints, navaids, airports, runways, SID/STAR diagrams, sector frequencies, `[GEO]`, `[ARTCC*]`, `[REGIONS]`, `[LABELS]` and `.ese` free text (one map per group under `ES_FREETEXT`);
- `AlertParameters.xml` with the FIR's terminal and en-route volumes, `Misc.xml` with the FIR airports as ground-track filter, and `Profile.xml` with the sector's AIRAC.

Colours, labels, strips, performance, ATIS, CPDLC, MET, SSR and track files are copied from the template unchanged. Plugins are never copied: the output has no `Plugins` folder, and converting into an older ScopeBridge output removes the one an earlier version copied there. When the template is the same FIR, its radar sites, DEM regions and coastline are kept; otherwise an SSR and a surface radar are placed at each airport with runways. The output folder must be new or a previous ScopeBridge output; the template and the EuroScope files are never changed.

Batch use: `ScopeBridge.exe --es-to-vatsys <sector.sct> <template-profile> <output-profile> [sector.ese]`.

## ARTCC compatibility

The facility comes from the profile's `ArtccId`; nothing is hard-coded to ZME. ScopeBridge finds the corresponding `ARTCCs/<ArtccId>.json`, resolves a STARS `SelectedVideoMapIds` entry against the display facility's `starsConfiguration.videoMapIds` (or its parent facility), maps ERAM `ActiveGeoMap` and `MapFilters` through the facility's geo-map list and feature filters, and supports tower-cab, ASDEX and SAID displays. It looks for GeoJSON files in `VideoMaps/<ArtccId>/` or in a directly selected ARTCC map folder. Tested with profiles from ZDC, ZLA, ZME, ZNY, ZOA and ZSU. If CRC has changed its facility data since a profile was saved, out-of-range map numbers are reported; unselected maps remain available in the renderer panel but start hidden.

Generated `.ese` positions and frequencies come from CRC facility data; position coordinates use the selected profile view center because CRC positions do not supply per-position coordinates. CRC profile/map data cannot reproduce the external NAV/TopSky/other-plugin setup of the original ZME package. Source files are never changed.

## X-Plane Custom Data navigation

The optional X-Plane data field (an X-Plane Custom Data folder) has four checkboxes, all off by default so the sectors do not get huge: Fixes, VOR / NDB, Airways and CIFP summary. Profile area only is on by default; it keeps fixes and navaids within twice the CRC display range around the selected profile center, limited to 80 to 500 NM. Airways are kept when both endpoints are in that regional navigation set. Only checked categories are read and written. `earth_fix.dat`, `earth_nav.dat`, and `earth_awy.dat` are converted to regional fixes, navaids, and airway records. `CIFP/*.dat` is scanned and its procedure counts are recorded as comments; converting the SID/STAR/approach routes themselves would need a separate EuroScope procedure mapping. The Custom Data folder is read-only and is never copied or modified. The GUI also includes a live profile search field and larger scrollable profile/sector selectors.

## Build

Build the Qt 6 / C++17 app using the MinGW toolchain compatible with your Qt installation. The project includes only its own source; package assets are copied from the surrounding Jurinas Renderer workspace. On the current development machine:

```powershell
$env:PATH="I:\Qt\Tools\mingw1310_64\bin;I:\Qt\6.11.2\mingw_64\bin;$env:PATH"
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_PREFIX_PATH="I:/Qt/6.11.2/mingw_64" -DCMAKE_CXX_COMPILER="I:/Qt/Tools/mingw1310_64/bin/g++.exe" -DCMAKE_MAKE_PROGRAM="I:/Qt/Tools/mingw1310_64/bin/mingw32-make.exe"
cmake --build build
```

The CMake build downloads Qlementine from its pinned v1.4.2 commit on GitHub. `QLEMENTINE_SANDBOX` and `QLEMENTINE_SHOWCASE` are disabled. Offline builders may set `-DFETCHCONTENT_SOURCE_DIR_QLEMENTINE=<local-source-directory>` to a local copy of that commit. Package Qlementine's MIT license alongside the portable app.

The renderer DLL must be built as x86 using `plugin/build.bat` in a Visual Studio x86 Native Tools environment; the Qt GUI is x64. For a standalone checkout, apply [`renderer-world-polygons.patch`](renderer-world-polygons.patch) to the matching renderer workspace before building; it includes layer defaults and UTF-8 panel labels. Copy the resulting `plugin/bin/JurinasRenderer.dll` to `build/release/assets/JurinasRenderer.dll`, and the workspace's `ZME/Plugins/TopSky` and `ZME/Settings/Symbology.txt` to `build/release/assets/TopSky` and `build/release/assets/Symbology.txt`. Deploy Qt with `windeployqt` and copy `build/ScopeBridge.exe` into `build/release` before distributing that directory. If an asset is missing, the app reports it and does not write the PRF.

For batch use: `ScopeBridge.exe --convert <profile.json> <output-directory> [VideoMaps-folder] [base-sector.sct] [X-Plane-Custom-Data]`.

## CRC → vatSys

Switch to CRC → vatSys to turn a CRC ARTCC (for example `ZOA`) into a vatSys profile. Pick the ARTCC from the list of ARTCCs CRC has downloaded (`%LOCALAPPDATA%\CRC\ARTCCs`), the CRC `VideoMaps` folder, and a vatSys template profile; the output folder `<ARTCC> ARTCC (ScopeBridge)` is placed beside the template.

- `Sectors.xml`: one sector per CRC position (ARTCC and every child facility), named by callsign, with its frequency;
- `Positions.xml`: an ASD display for each ERAM geo map group, each STARS area (centre and range from the area) and each tower (tower cab, ASDE-X and SAID maps, centred on the tower), listing the sectors of that facility;
- `Maps/CRC/<facility>/`: each GeoJSON video map those displays use (or every ARTCC map with *Also convert maps no display uses*). Lines keep CRC's solid/dashed style, points with text become labels and the others symbols; polygons are filled on tower and ASDE-X maps and drawn as outlines elsewhere. STARS maps keep their number in the name, e.g. `NCT_041_RVMNCT941S`;
- `Airspace.xml` from CRC's `NavData.dat`: airports (with runway thresholds), fixes and airways around the ARTCC. NavData does not tie DPs/STARs to runways, so no SIDs/STARs are written;
- `Radars.xml`: an SSR at each ERAM visibility centre and STARS area and a surface radar at each tower; `Misc.xml` filters ground tracks at the tower airports; `DEM.xml` covers the ARTCC; `Profile.xml` takes the AIRAC from the NavData date.

CRC has no airspace geometry, so `Volumes.xml` is empty: sectors have no jurisdiction area, conflict alerts are off, and jurisdiction and hand-offs are manual. Colours, labels, strips, performance, ATIS, CPDLC, MET, SSR and track files come from the template; its jurisdiction rules and restricted areas are not copied. CRC files are never changed.

Batch use: `ScopeBridge.exe --crc-to-vatsys <ARTCC id or ARTCC json> <template-profile> <output-profile> [VideoMaps] [--all-maps] [--no-navdata]`.

### CRC → vatSys: limitations and open questions

**Status.** The output has not been loaded in vatSys yet. Converting ZOA gives 265 sectors, 96 displays (13 ERAM, 49 STARS, 34 tower), 621 video maps and an `Airspace.xml` with about 6,800 fixes, 870 airports and 790 airways; every written XML file parses. The shared profile-writing code (`src/vatsys/profilefiles.*`) was moved out of the EuroScope → vatSys converter, whose output for ZSHA and ZBPE is unchanged. Places far from the ARTCC's core (such as Kwajalein, which ZOA owns through its oceanic airspace) get their own small area for NavData and DEM tiles instead of stretching one bounding box across the Pacific. The ARTCC picker is a list, not a combo box: Qlementine recurses without end when it styles a combo box popup with Qt 6.12.

**Limitations of the CRC data:**

- **No airspace volumes.** CRC has no sector geometry, so `Volumes.xml` is empty. Sectors have no jurisdiction area, conflict alerts (STCA/MTCA) are off, and jurisdiction and hand-offs are manual.
- **No SIDs/STARs.** `NavData.dat` lists DPs and STARs but does not tie them to an airport or runway, which vatSys requires, so `SIDSTARs` is empty.
- **Fixes and navaids are not distinguished.** NavData has one list of points, so VORs and NDBs are written as fixes without a frequency.
- **Radar sites are generated**, not real: an SSR at each ERAM visibility centre and STARS area and a surface radar at each tower.
- **Display ranges are estimates.** STARS displays use the area's surveillance range, ERAM displays 600 NM and towers 10 NM; tower displays without a tower location fall back to the airport position, and displays with no known location are left out.
- **Map styling is simplified.** Colours, line thickness, STARS brightness categories and text size/offsets from the GeoJSON are not carried over; symbols are mapped to three vatSys types (airports → `Reticle`, waypoints/intersections → `HollowTriangle`, everything else → `DotFillCircle`); filled polygons lose their holes.
- **Video maps that are not valid GeoJSON are skipped** and listed in the warnings (CRC's ZAN and ZSU folders each contain one).
- Airways keep only their longest run of consecutive fixes inside the ARTCC area (vatSys takes one route per airway name); duplicate fix names inside the area keep the first one.

**vatSys format details to verify on first load:**

- Filled polygons are written as `<Infill>` in a separate `Type="System"` map named `<map>_FILL`; real profiles only use `Infill` in `Ground_*` maps.
- `AlertParameters.xml` has an empty `<ConflictAlerts />` because there are no volumes to alert on.
- `SystemRunways` lists each ARTCC airport's runways as self-closing `<Runway Name="…" DataRunway="…" />` elements with no SIDs or STARs.
- Display `DefaultRange`/`VisibilityRange` units are assumed to be nautical miles.
