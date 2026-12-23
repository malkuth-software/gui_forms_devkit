# Third-party notices

Pocket Reference's own source is MIT (`LICENSE`). It bundles no third-party
source, font or image of its own: its icon is `assets/app-icon.svg`, the
mockups' pictures are its own (`assets/snapshots/README.md`), and its
reference text is generated from GUI.Forms' documentation by
`tools/make_reference_text.py`.

A built package carries content that keeps its own licence:

| Content | Comes from | Licence and notice |
|---|---|---|
| GUI.Forms and its fonts, icons and third-party parts | the GUI.Forms SDK the build links | the SDK's `share/licenses/GUIForms` (its `LICENSE`, `THIRD_PARTY_NOTICES.md` and each font's licence), copied into the package's `licenses/` by `tools/package.py` |
| The LLVM C++ runtime (macOS) | the harness's runtime | Apache-2.0 WITH LLVM-exception, copied into `licenses/LLVM` |
| STXlib | the SDK's `stx/share/licenses/stxlib` | STXlib's licence, as the SDK installs it |
| stx_map and its built-in world map (Natural Earth, public domain) | the SDK's `share/licenses/stx_map` | MIT (`LICENSE`); the map's origin is in `PROVENANCE.md`. Both are copied into `licenses/stx_map` |
| VST3 interface headers (`vst3_pluginterfaces` v3.8.1_build_84), only in a build with GUI_Host's VST3 adapter | the devkit's GUI_Host view, at commit `4f547e8e102b47de4a8b8aaf343c73b700786372` of `steinbergmedia/vst3_pluginterfaces` | MIT, Copyright (c) 2026, Steinberg Media Technologies GmbH; the text is `../programs/packaging/licenses/vst3/vst3_pluginterfaces-LICENSE.txt`, copied to `licenses/vst3_pluginterfaces.txt` |
