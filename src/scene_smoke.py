"""Offline vhsim smoke test. Uses only staged, locally compiled SDK test binaries."""
from pathlib import Path
import ctypes as c, subprocess, time, re, shutil, hashlib, json, sys
from ctypes import wintypes as w
build=Path(sys.argv[1]).resolve()
asi=Path(sys.argv[2]).resolve()
sim=build/'vhsim'
work=build/'guard-scratch'
work.mkdir(exist_ok=True)
for p in (sim/'vhsim.exe',sim/'ViceHook.dll',asi):
    shutil.copyfile(p,work/p.name)
K=c.WinDLL('kernel32',use_last_error=True)
K.CreateEventW.argtypes=[w.LPVOID,w.BOOL,w.BOOL,w.LPCWSTR];K.CreateEventW.restype=w.HANDLE
K.OpenFileMappingW.argtypes=[w.DWORD,w.BOOL,w.LPCWSTR];K.OpenFileMappingW.restype=w.HANDLE
K.MapViewOfFile.argtypes=[w.HANDLE,w.DWORD,w.DWORD,w.DWORD,c.c_size_t];K.MapViewOfFile.restype=w.LPVOID
K.UnmapViewOfFile.argtypes=[w.LPCVOID];K.GetTickCount64.restype=c.c_ulonglong
for f in (K.SetEvent,K.ResetEvent,K.CloseHandle):f.argtypes=[w.HANDLE]
def run(case,steps):
    args=[str(work/'vhsim.exe'),str(work/'Rewind.asi')]
    for v in ['PLAYER_PED_ID=7','DOES_ENTITY_EXIST=1','GET_ENTITY_HEALTH=150','GET_VEHICLE_ENGINE_HEALTH=1000.0','IS_VEHICLE_WINDOW_INTACT=1']:
        args+=['--result',v]
    for n in steps:
        args+=['--ticks',str(n),'--key','0xc0']
    args+=['--ticks','8','--expect','Rewind: Vice Air v1 timing ready','--expect','Rewind: scene entry,']
    trace=work/(case+'.log')
    mapping=None;view=None;edges=[];fired=False;started=None
    with trace.open('wb') as out:
        p=subprocess.Popen(args,cwd=work,stdout=out,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW)
        h=K.CreateEventW(None,True,case=='blocked',f'Local\\ViceAirSceneV1-{p.pid}')
        assert h
        try:
            deadline=time.monotonic()+35
            while p.poll() is None:
                if time.monotonic()>deadline:
                    p.kill();raise RuntimeError('scratch simulator timed out')
                if not view:
                    mapping=K.OpenFileMappingW(4,False,f'Local\\ViceAirTenetV1_{p.pid}')
                    if mapping:
                        view=K.MapViewOfFile(mapping,4,0,0,64)
                        assert view
                if view:
                    v=(c.c_uint*16).from_address(view)
                    a=v[0];stamp=(v[2],v[3],v[8])
                    if a and not a&1 and v[1]==0x31544156 and v[0]==a and (not edges or edges[-1]!=stamp):
                        edges.append(stamp)
                        if case=='cancel' and stamp[0]==1 and not fired:
                            fired=True;started=time.monotonic()
                if started:
                    # 40 game ticks per key (~1.33 s). Interrupt a rewind, then turn the
                    # scene signal off briefly and back on. It settles while still held.
                    elapsed=time.monotonic()-started
                    want=.14<elapsed<.29 or .40<elapsed<.56
                    assert (K.SetEvent if want else K.ResetEvent)(h)
                time.sleep(.004)
        finally:
            if view:K.UnmapViewOfFile(view)
            if mapping: K.CloseHandle(mapping)
            K.CloseHandle(h)
    t=trace.read_text('utf8',errors='replace').split('\npass expect')[0]+'\n'
    assert p.returncode==0 and t.count('  key 192\n')==len(steps),(p.returncode,t[-350:])
    assert t.count('Rewind: scene entry,')==1
    if case=='blocked':
        assert not any(e[0] for e in edges) and 'Rewind: start,' not in t
        assert 'Rewind: scene exit' not in t and 'native ENTITY::GET_ENTITY_COORDS' not in t.split('Rewind: scene entry,')[-1]
    else:
        _,a,b=t.split('  key 192\n')
        assert a.count('Rewind: start,')==1 and 'Rewind: end,' not in a
        assert a.count('Rewind: reverse audio cancel')==1
        assert a.count('Rewind: scene entry, cancelled, history cleared')==1 and a.count('Rewind: scene exit')==1
        assert b.count('Rewind: start,')==1 and b.count('Rewind: end,')==1
        assert t.count('Rewind: exact debris only, full object scan disabled')==2
        assert t.count('Rewind: reverse audio finish')==1
        # A final idle notification on DLL unload may precede simulator exit.
        assert [e[0] for e in edges] in ([0,1,0,1,2],[0,1,0,1,2,0]),edges
        if len(edges)==6:assert edges[5]==(0,edges[4][1],0)
        assert edges[1][1]==edges[2][1] and edges[3][1]==edges[4][1] and edges[1][1]!=edges[3][1]
        assert edges[2][2]==0 and 200<edges[4][2]<15250
        before=float(re.search(r'Rewind: start, ([0-9.]+) s recorded',a)[1])
        fresh=float(re.search(r'Rewind: start, ([0-9.]+) s recorded',b)[1])
        assert fresh>0 and fresh<before,(before,fresh)
        print('Recorded seconds before scene',before,'after',fresh)
    print('PASS',case,edges)
    return edges
lines={'sha256':hashlib.sha256(asi.read_bytes()).hexdigest(),'blocked':run('blocked',[15]),'cancel':run('cancel',[92,20])}
(work/'verified.json').write_text(json.dumps(lines,indent=2))
