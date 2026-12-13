from pathlib import Path
base=Path(__file__).parent
roles=(base/'gallery-base.css').read_text()
def css(idx):
    ink,muted,highlight,sky,base,sink,washed,frame=[
        ('#f5f5e7','#c3d6ce','#ffd663','#8bd7f7','#16382f','#112c27','#255971','#afc3b5'),
        ('#f4f2e9','#cbcdd3','#fbd570','#93d8ff','#262933','#20222b','#385868','#b2bac6'),
        ('#163044','#4e646e','#126d68','#0c736e','#efeeee','#f9f8f7','#bce1d4','#adbbba')][idx]
    def native(detail):return 'primitive: material-study; stock: %d; relief: %d;'%(idx,detail)
    return f"""
:root {{
 color-scheme: light dark;
 selection-ink-on-selection: {ink} on {washed};
 selection-line: {sky};
 ink-on-paper: {ink} on {base};
 ink-on-soft-paper: {ink} on {base};
 muted-ink-on-paper: {muted} on {base};
 command-link-ink-on-paper: {sky} on {base};
 success-on-paper: {highlight} on {base};
}}
{roles}
* {{ color:{ink}; glyph-color:{ink}; muted-color:{muted}; outline-color:{highlight}; }}
:family(window),:family(panel),:family(card),:family(notice),:family(tool-tip) {{ background:{base}; border:0px solid #00000000; }}
:family(panel)::role(face) {{ {native(8)} }}
.shell-canvas::part(face),.navigation-paper::part(face) {{ {native(8)} }}
panel.atelier-ground::part(face) {{ {native(0)} }}
.panel::part(face), .paper::part(face),.canvas-cool::part(face),.canvas-mist::part(face),.container-face::part(face), .status-strip::part(face), .lifecycle-face::part(face) {{ background: #00000000; }}
group-box::part(face),scaled-group-box::part(face) {{ {native(8)} }}
check-box:family(choice)::part(well) {{ {native(9)} }}
radio-button:family(choice)::part(well) {{ {native(10)} }}
radio-button:family(choice)::part(indicator) {{ {native(11)} }}
check-box:family(choice)::part(indicator) {{ {native(12)} }}
check-box.atelier-toggle::part(indicator),.status-strip check-box:family(choice)::part(indicator) {{ {native(5)} }}
track-bar:family(progress)::part(track) {{ {native(13)} }}
progress-bar:family(progress)::part(track) {{ {native(3)} }}
list-view::part(well) {{ {native(8)} }}
:family(menu-item)::role(face) {{ {native(6)} }}
:family(command-button)::role(face) {{ {native(14)} }}
:family(editor)::role(face) {{ {native(3)} }}
:family(button), :family(accent-button), :family(command-button) {{ color:{ink};glyph-color:{ink};background:{base};border:1px solid {frame};border-radius:4px; }}
button::part(face), button:family(button)::part(face),button:family(accent-button)::part(face) {{ {native(2)} }}
button:disabled, check-box:disabled, radio-button:disabled {{color:{muted};}}
button:state(selected) {{ color:{highlight}; }}
:family(editor),:family(choice),:family(progress) {{color:{ink};background:{sink};border:1px solid {frame};border-radius:3px;}}
:family(editor)::role(well) {{ {native(3)} }}
track-bar:family(button)::part(thumb) {{ {native(5)} }}
progress-bar:family(progress)::part(fill) {{ {native(4)} }}
:family(menu-item) {{color:{ink};background:{base};}}
:family(menu-item):hover, :family(menu-item):state(selected) {{background:{washed};color:{ink};}}
.heading,.page-title,.navigation-heading {{color:{highlight};}}
.positive,.accent-text {{color:{sky};}}
.muted {{color:{muted};}}
track-bar:family(progress)::part(fill),:family(progress)::role(fill) {{ {native(4)} }}
:family(progress):state(selected) {{ background:{sky}; color:{ink}; border:1px solid {sky}; }}
:family(choice):checked, :family(choice):indeterminate {{glyph-color:{highlight};color:{ink};}}


:family(panel)::role(divider) {{background:{frame};}}
v-scroll-bar::part(thumb),h-scroll-bar::part(thumb),scrollable-control::part(horizontal-thumb),scrollable-control::part(vertical-thumb) {{ background: {washed}; border:1px solid {frame};border-radius:6px; }}
:family(progress)::role(track) {{background:{sink}; border:1px solid {frame};}}
tab-control::part(tab),page-strip::part(tab) {{background:{base};border:1px solid {frame};}}
tab-control::part(tab):state(selected),page-strip::part(tab):state(selected) {{background:{washed};color:{ink};box-shadow: inset 0 2px 0 {highlight};}}
progress-bar:family(progress)::part(fill):state(selected), track-bar:family(progress)::part(fill):state(selected) {{ {native(4)} }}
:family(progress):state(selected)::role(fill),:family(progress)::role(fill):state(selected) {{ background: {sky};border:1px solid {sky}; }}
:family(button):state(selected),:family(panel):state(selected) {{ color:{ink}; background:{washed}; }}
:family(progress):state(selected)::role(indicator) {{background:{highlight};}}
.shell-canvas::part(face), panel.shell-canvas::part(face),scaled-panel.shell-canvas::part(face) {{ background:{base}; {native(8)} }}

panel.atelier-ground::part(face) {{ {native(0)} }}
:family(selection):state(selected),:family(selection):hover,:family(selection):state(selected):hover {{ background:{washed};border:1px solid {sky};color:{ink};glyph-color:{ink}; }}
:family(link),:family(visited-link),link-label,link-label:family(link),link-label:family(visited-link) {{color:{sky};glyph-color:{sky};}}
:family(command-button):state(selected) {{color:{ink};background:{washed};}}
list-view:family(selection)::role(face):state(selected),list-view:family(selection)::role(selection):state(selected) {{background:{washed};border:1px solid {sky};}}

:family(editor), :family(editor):focus {{color:{ink};background:{sink};}}
text-box::part(well) {{background:{sink};border:1px solid {frame};}}
.shell-canvas, scaled-panel.shell-canvas, panel.shell-canvas {{background:{base};border: none;}}
.rule-line::part(face) {{background:{highlight};}}
"""
for i,name in enumerate(["green","slate","nacre"]):
    sheet=css(i)

    (base/(name+".theme.css")).write_text(sheet)
