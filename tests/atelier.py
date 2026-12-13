"""Local macOS integration probes. Put GUI.Forms/tools on PYTHONPATH."""
from pathlib import Path
from mcp_client import McpClient
import sys,time,os,json
def start(exe,options,label):
    return McpClient(['/bin/sh','-c','exec "$@" 2>'+label+'.log','test',str(Path(exe).resolve()),'--mcp-fcfs']+options,environment=dict(os.environ,GUI_FORMS_MCP_ATTACH='0'))
def call(tool,**args):
    ok,msg,imgs=m.call(tool,args,timeout=35)
    if not ok:raise RuntimeError((tool,msg[:470]))
    return msg,imgs
def state(name):
    text=call('snapshot',bounds=True)[0]
    Path(name+'.txt').write_text(text)
    return text
def click(target):call('pointer',action='click',target=target)
def snap(name):
    time.sleep(.24)
    Path(name+'.png').write_bytes(call('capture',scale=1.0)[1][0])
    print(name,flush=True)
if sys.argv[1]=='pocket':
 for key in ['euclid','nacre','reference']:
    m=start('../PocketReference.app/Contents/MacOS/PocketReference',[] if key=='reference' else ['--interface',key],key)
    try:
        print(state(key)[:220])
        snap(key)
        if key=='euclid':
            click('board.slate');click('shape.right');snap('right')
        if key=='nacre':
            click('track.pool');click('menu.listen');snap('pools')
        if key=='reference':
            print(call('interface_list')[0][:165])
            call('act',target='menu.mockups',action='expand')
            menu=state('menu')
            print(menu[-660:])
            import re
            sub=next(t for t in menu.splitlines() if 'mockups.mockups' in t)
            call('act',target=re.search(r'\[([^\]]+)\]',sub)[1],action='expand')
            menu=state('submenu')
            assert 'interface.nacre' in menu and 'interface.euclid' in menu
            snap('submenu')
            call('keyboard',keys=['Escape','Escape'])
            for name in ['euclid','nacre']:
                print(call('interface_open',id=name)[0][:178])
            print(call('windows')[0][-630:])
    finally:m.close()
else:
 m=start('../Gallery.app/Contents/MacOS/GUI.Forms Gallery',sys.argv[2:],'gallery')
 try:
    print(state('stock')[:250])
    snap('before')
    click('gallery.controls.check.0')
    for theme in ['green','slate','nacre','stock']:
        click('material.'+theme);snap(theme)
        snapshot=state(theme)
        assert 'value="checked"' in next(row for row in snapshot.splitlines() if '[gallery.controls.check.0]' in row)
    for row in ['values','text-and-input','instruments']:
        if '[gallery.page.'+row+']' not in snapshot: continue
        click('gallery.page.'+row)
        if row=='values':call('act',target='gallery.slider',action='set_value',value='68')
        for key in ['green','nacre']:
            click('material.'+key);snap(row+key)
            actual=state(row+key)
            assert 'selected' in next(s for s in actual.splitlines() if '[gallery.page.'+row+']' in s)
            if row=='values':
                for target in ['gallery.slider','gallery.progress']:
                    assert 'value=68' in next(s for s in actual.splitlines() if '['+target+']' in s)
 finally:m.close()
