# Third-party notices

gui_forms_devkit's own source is MIT (`LICENSE`). Pocket Reference is MIT
too (`pocket_reference/LICENSE`, `pocket_reference/THIRD_PARTY_NOTICES.md`).

Content that keeps its own licence:

| Content | Where | Licence and notice |
|---|---|---|
| GUI.Forms, its fonts, icons and third-party parts | the GUI.Forms SDK every build links; programs and packages copy its `share/licenses/GUIForms` | the SDK's `LICENSE` and `THIRD_PARTY_NOTICES.md` |
| The packaged programs' licence texts (LLVM runtime, VST3 interface headers) | `programs/packaging/licenses/`, listed by `programs/packaging/licenses.json` | each text as named there |
| The app template's notices | `harness/templates/app/THIRD_PARTY_NOTICES.md` | as listed there |
| Licence texts for generated apps (MIT, PolyForm Noncommercial, proprietary) | `harness/templates/licenses/` | templates an app chooses from; not the devkit's licence |
| VST3 interface headers (`vst3_pluginterfaces`, v3.8.1_build_84) | not in this repository: the build fetches them for `views/gui_host/vst3`, at the commit named in `views/CMakeLists.txt` | MIT, below |

## vst3_pluginterfaces

    MIT License

    Copyright (c) 2026, Steinberg Media Technologies GmbH

    Permission is hereby granted, free of charge, to any person obtaining a copy
    of this software and associated documentation files (the "Software"), to deal
    in the Software without restriction, including without limitation the rights
    to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
    copies of the Software, and to permit persons to whom the Software is
    furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be included in all
    copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
    IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
    FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
    AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
    LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
    OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
    SOFTWARE.
