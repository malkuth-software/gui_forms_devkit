import json,hashlib
from pathlib import Path
path=Path(__file__).with_name('theme.json')
theme=json.loads(path.read_text())
theme['sheet']['sha256']=hashlib.sha256(path.with_name(theme['sheet']['path']).read_bytes()).hexdigest()
path.write_text(json.dumps(theme,indent=2)+'\n')
