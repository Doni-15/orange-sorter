from pathlib import Path
from hashlib import sha256
import subprocess, re, difflib
stage=Path(__file__).resolve().parents[1]
def manifest(p): return dict((n,h) for h,n in (x.split('  ',1) for x in p.read_text().splitlines()))
def digest(x):return sha256(x.encode()).hexdigest()
def norm(x):return re.sub(r'\s+','',x)
old=manifest(stage/'evidence/protected-before.sha256')
direct=manifest(stage/'evidence/source.sha256')
old.update(direct)
samples={}
for p in Path('artifact').rglob('*.md'):
 if p.name not in ('source-review.md','005-source-review.md','006-source-review.md','implementation-report.md','002-implementation-report.md','003-implementation-report.md'): continue
 for m in re.finditer(r'^```(?:cpp|c\+\+|h|hpp|c)\s*\n(.*?)^```',p.read_text(),re.M|re.S):
  for txt in (m[1],m[1].rstrip()+'\n'):
   samples[digest(txt)]=(str(p),txt)
out=[]
unconfirmed=[]
gates=[]
for n,h in sorted(old.items()):
 f=Path(n)
 if not f.exists() or sha256(f.read_bytes()).hexdigest()==h or n.endswith('11-requirements-traceability.md'):continue
 current=f.read_text()
 ref,prior=samples.get(h,(None,None))
 head=subprocess.run(['git','show',f'HEAD:{n}'],capture_output=True,text=True).stdout
 if digest(head)==h:ref,prior='HEAD',head
 if prior is None:
  lines=current.splitlines(keepends=True)
  starts=[i for i,x in enumerate(lines) if x.startswith('namespace ') and x.rstrip().endswith('{')]
  ends=[i for i,x in enumerate(lines) if x.startswith('}') and 'namespace' in x]
  for a in starts:
   for b in ends:
    if b<=a:continue
    inner=[x[4:] if x.startswith('    ') else x for x in lines[a+1:b]]
    patterns=[inner]
    in_access=False
    def strip_class_indent(line):
     global in_access
     if re.match(r'    (public|private|protected):',line):
      in_access=True
     if in_access and not line.startswith('    ') and line.strip():
      in_access=False
     return line[4:] if in_access and line.startswith('    ') else line
    patterns.append([strip_class_indent(x) for x in inner])
    for core in patterns:
     for first in ('','\n'):
      for last in ('','\n'):
       for keep in (True,False):
        c=''.join(lines[:a+1])+first+''.join(core)+last+''.join(lines[b:])
        if not keep: c='\n'.join(x.rstrip() for x in c.split('\n'))
        variations=[c]
        if n.endswith('Display.hpp'):
         pattern=r'    DisplayError showSortingSummary\([\s\S]*?\);'
         variations.append(re.sub(pattern,lambda _:re.search(pattern,head)[0],c,count=1))
        for v in tuple(variations):
         if n.endswith('GateActuator.hpp'):
          variations.append(v.replace('#include <ESP32Servo.h>\n#include <cstdint>','#include <cstdint>\n#include <ESP32Servo.h>'))
          variations.append(v.replace('#include <ESP32Servo.h>\n#include <cstdint>','#include <cstdint>\n\n#include <ESP32Servo.h>'))
        for v in variations:
         if digest(v)==h: ref,prior='inverse formatting with exact SHA-256 match',v
 if n.endswith('Logger.hpp') and 'zlevelLabel(level)' in current and 'zlevelLabel(level)' not in head:
  status_hint='Semantic native compile regression: unresolved zlevelLabel (see acceptance-native-logger.txt)'
 else:
  status_hint=None
 if prior is None:
  status=status_hint or 'Original exact bytes unavailable for this surrounding file'
  unconfirmed.append(n)
 else:
  status='Whitespace-only' if norm(prior)==norm(current) else 'Semantic difference needs review'
  if n.endswith('GateActuator.hpp') and norm(prior.replace('#include <cstdint>','').replace('#include <ESP32Servo.h>',''))==norm(current.replace('#include <cstdint>','').replace('#include <ESP32Servo.h>','')) and status!='Whitespace-only':
   status='Whitespace and order of two independent includes; verify with targeted builds'
  if status=='Semantic difference needs review':unconfirmed.append(n)
 out.extend([f'{n}: {status}\n',f'  original SHA-256 {h}\n',f'  current SHA-256  {sha256(f.read_bytes()).hexdigest()}\n'])
 if ref:out.append(f'  original authenticated via {ref}\n')
 if n in direct:gates.append((n,status))
print(''.join(out),end='')
print('Stage 9 manifest exceptions:',gates)
print('Surrounding files requiring a separate recovery/comparison:',unconfirmed)
assert all(status=='Whitespace-only' for _,status in gates)
