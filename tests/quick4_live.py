import os,sys,time,json,subprocess
from pathlib import Path
from PIL import ImageGrab
if len(sys.argv) != 4:
 raise SystemExit('Usage: python tests/quick4_live.py /path/to/quick4 /path/to/SkellSmileCapture /new/evidence/dir')
quick4, renderer, output = map(Path, sys.argv[1:])
sys.path.insert(0,str(quick4/'tools'))
from native_pointer import Pointer
out=output.resolve();out.mkdir(parents=True,exist_ok=False)
if not os.environ.get('DISPLAY') or os.environ.get('QUICK4_PRIVATE_DISPLAY') != os.environ.get('DISPLAY'):
 raise SystemExit('Run on an explicitly marked private Xvfb display, with a window manager')
proc=subprocess.Popen([str(renderer.resolve()),'--live',str(out)],stdout=open(out/'run.log','w'),stderr=subprocess.STDOUT)
def wait_state(predicate,timeout=4):
 end=time.monotonic()+timeout
 while time.monotonic()<end:
  if proc.poll() is not None:raise RuntimeError(f'App exited {proc.returncode}: {(out/"run.log").read_text()}')
  try:
   j=json.loads((out/'state.json').read_text())
   if predicate(j):return j
  except (OSError,ValueError):pass
  time.sleep(.07)
 raise RuntimeError(f'Expected state not reached: {j}')
def snap(pointer,name):
 pointer.screenshot(out/(name+'-desktop.png'))
 from PIL import Image
 im=Image.open(out/(name+'-desktop.png'));x,y,w,h=j['editorBounds'];im.crop((x,y,x+w,y+h)).save(out/(name+'.png'))
def point(key,fx=.5,fy=.5):
 x,y,w,h=j[key];return round(x+w*fx),round(y+h*fy)
try:
 j=wait_state(lambda x: not x['settings']);print('initial',j,flush=True)
 with Pointer() as ptr:
  first=j['preset'];ptr.click(*point('nextBounds'));j=wait_state(lambda x:x['preset']==(first+1)%16)
  ptr.click(*point('previousBounds'));j=wait_state(lambda x:x['preset']==first)
  ptr.click(*point('previousBounds'));j=wait_state(lambda x:x['preset']==(first+15)%16)
  ptr.click(*point('nextBounds'));j=wait_state(lambda x:x['preset']==first)
  ptr.click(*point('presetBounds',.85,.7));j=wait_state(lambda x:x['presetPopup']);time.sleep(.2);snap(ptr,'preset-popup')
  ptr.key('Escape');j=wait_state(lambda x:not x['presetPopup']);print('PASS: preset arrows including wrap, popup opening and dismissal',flush=True)
  dx,dy=point("dialBounds",.5,.45);ptr.move(dx,dy);j=wait_state(lambda x:x['hover']);time.sleep(.15);snap(ptr,'hover');print('hover',j,flush=True)
  # Native mouse down, upward drag, mouse up through the actual JUCE peer.
  ptr.t.XTestFakeButtonEvent(ptr.d,1,1,0);ptr.x.XFlush(ptr.d);time.sleep(.07)
  for i in range(1,9):ptr.move(dx,dy-i*10);time.sleep(.045)
  ptr.t.XTestFakeButtonEvent(ptr.d,1,0,0);ptr.x.XFlush(ptr.d)
  time.sleep(.4)
  j=wait_state(lambda x: x['intensity']>40);print('drag',j,flush=True)
  ptr.move(*point("moonBounds",.5,.50));time.sleep(.25);ptr.click(*point("moonBounds",.5,.50));j=wait_state(lambda x:x['settings'] and x['corruptionVisible']);print('open',j,flush=True);snap(ptr,'settings')
  def drag_at(start,dx,dy):
   ptr.move(*start);ptr.t.XTestFakeButtonEvent(ptr.d,1,1,0);ptr.x.XFlush(ptr.d);time.sleep(.08)
   for i in range(1,9):ptr.move(round(start[0]+dx*i/8),round(start[1]+dy*i/8));time.sleep(.035)
   ptr.t.XTestFakeButtonEvent(ptr.d,1,0,0);ptr.x.XFlush(ptr.d);time.sleep(.35)
  original=j['panelBounds'];drag_at((original[0]+45,original[1]+15),65,35)
  j=wait_state(lambda x:x['panelBounds'][0]>original[0]+40 and x['panelBounds'][1]>original[1]+20);print('panel moved',j,flush=True)
  moved=j['panelBounds'];drag_at((moved[0]+moved[2]-7,moved[1]+moved[3]-7),45,35)
  j=wait_state(lambda x:x['panelBounds'][2]>moved[2]+25 and x['panelBounds'][3]>moved[3]+20);print('panel resized',j,flush=True);snap(ptr,'resized-panel')
  before=j['sync'];ptr.click(*point("syncBounds"));j=wait_state(lambda x:x['sync']!=before);print('sync',j,flush=True)
  before=j['skin'];ptr.click(*point("skinBounds"));j=wait_state(lambda x:x['skin']!=before);print('skin',j,flush=True)
  ptr.click(*point("liteBounds"));j=wait_state(lambda x:x['lite']);print('lite',j,flush=True)
  before=j['corruption'];ptr.click(*point("corruptionBounds",.85,.5));j=wait_state(lambda x:x['corruption']>before+.1);print('corruption',j,flush=True);snap(ptr,'changed-settings')
  ptr.click(j['panelBounds'][0]+j['panelBounds'][2]-16,j['panelBounds'][1]+16);j=wait_state(lambda x:not x['settings'] and not x['corruptionVisible']);print('closed',j,flush=True);snap(ptr,'closed')
 (out/'stop').touch();proc.wait(timeout=6);assert proc.returncode==0,proc.returncode
 print('PASS: real native hover, drag, moon, panel move, panel resize, sync, skin, lite, corruption, close',flush=True)
finally:
 if proc.poll() is None:proc.terminate();proc.wait(timeout=5)
