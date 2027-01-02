"""Opt-in local interactive acceptance of the Windows file packages on a test drive."""
import ctypes as c
from ctypes import wintypes as t
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import re
import sqlite3
import subprocess as sp
import sys
import time
from zipfile import ZipFile

u = c.WinDLL("user32", use_last_error=True)
H = t.HWND
I = c.c_ssize_t
U = c.c_size_t
enumfn = c.WINFUNCTYPE(t.BOOL, H, I)


def api(name, result, *args):
    f = getattr(u, name)
    f.argtypes = args
    f.restype = result
    return f


owns = api("GetWindowThreadProcessId", t.DWORD, H, c.POINTER(t.DWORD))
children = api("EnumChildWindows", t.BOOL, H, enumfn, I)
each = api("EnumWindows", t.BOOL, enumfn, I)
getclass = api("GetClassNameW", c.c_int, H, t.LPWSTR, c.c_int)
send = api("SendMessageTimeoutW", I, H, t.UINT, U, I, t.UINT, t.UINT, c.POINTER(U))
post = api("PostMessageW", t.BOOL, H, t.UINT, U, I)
control = api("GetDlgItem", H, H, c.c_int)
cid = api("GetDlgCtrlID", c.c_int, H)
visible = api("IsWindowVisible", t.BOOL, H)
enabled = api("IsWindowEnabled", t.BOOL, H)
style = api("GetWindowLongW", t.LONG, H, c.c_int)
find = api("FindWindowW", H, t.LPCWSTR, t.LPCWSTR)
WM_CLOSE, WM_SETTEXT, WM_GETTEXT, BM_CLICK = 0x10, 0xC, 0xD, 0xF5
WINDOW = 'StringRipperFilesWindow'


def owner(h):
    pid = t.DWORD()
    owns(h, c.byref(pid))
    return pid.value


def kind(h):
    buf = c.create_unicode_buffer(150)
    getclass(h, buf, len(buf))
    return buf.value


def message(h, msg, w=0, l=0):
    result = U()
    if not h or not send(h, msg, w, l, 2, 2000, c.byref(result)):
        raise RuntimeError(f'no reply from control {h} for {msg}')
    return result.value


def label(h):
    buf = c.create_unicode_buffer(2048)
    message(h, WM_GETTEXT, len(buf), c.addressof(buf))
    return buf.value


def enter(h, value):
    buf = c.create_unicode_buffer(str(value))
    assert message(h, WM_SETTEXT, 0, c.addressof(buf))
    assert label(h) == str(value)


def widgets(h):
    result = []
    pid = owner(h)
    def collect(item, _):
        if owner(item) == pid:
            result.append(item)
        return True
    children(h, enumfn(collect), 0)
    return result


def windows(p):
    result = []
    if p.poll() is None:
        def collect(h, _):
            if owner(h) == p.pid and visible(h):
                result.append(h)
            return True
        each(enumfn(collect), 0)
    return result


def state(p):
    return [(kind(h), label(h), [(cid(widget), kind(widget), label(widget)[:130], bool(enabled(widget)))
        for widget in widgets(h) if visible(widget) and kind(widget) in ('Edit','Button','Static')])
        for h in windows(p) if kind(h) in (WINDOW, '#32770')]


def wait(p, predicate, timeout=14):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        result = predicate()
        if result:
            return result
        if p.poll() is not None:
            raise RuntimeError(f'early exit {p.returncode}')
        time.sleep(.045)
    raise RuntimeError(('dialog timeout', state(p)))


def click(h):
    assert h and visible(h) and enabled(h), h
    assert post(h, BM_CLICK, 0, 0)


@contextmanager
def launch(exe, base, *args):
    profile = base / 'user'
    profile.mkdir(exist_ok=True)
    env = dict(os.environ, LOCALAPPDATA=str(profile), TEMP=str(profile), TMP=str(profile))
    p = sp.Popen([str(exe), *args], cwd=base, env=env)
    try:
        yield p
    finally:
        if p.poll() is None:
            for h in windows(p):
                if owner(h) == p.pid and (kind(h)=='#32770' or kind(h).startswith('StringRipper')):
                    post(h, WM_CLOSE, 0, 0)
            try:
                p.wait(timeout=4)
            except sp.TimeoutExpired:
                print('Close only the remaining StringRipper test dialog.', flush=True)


def dialog(p, exclude=0):
    return next((h for h in windows(p) if h != exclude and kind(h) == '#32770'), None)


def installer(setup, base, parent, leaf, error=None):
    target = parent / leaf
    with launch(setup, base) as p:
        h = wait(p, lambda: dialog(p))
        edits = lambda: [v for v in widgets(h) if kind(v) == 'Edit' and visible(v)]
        wait(p, lambda: len(edits()) == 2)
        edit, preview = sorted(edits(), key=lambda e: style(e,-16) & 0x800)
        assert not style(edit,-16) & 0x800 and style(preview,-16) & 0x800
        enter(edit, parent)
        wait(p, lambda: label(preview) == str(target))
        if error == 'cancel':
            click(control(h, 2))
            assert p.wait(timeout=6) != 0 and not target.exists()
        else:
            assert label(control(h,1)).replace('&','') == 'Install files'
            click(control(h,1))
            if error:
                popup = wait(p, lambda: dialog(p,h))
                details = ' '.join(label(v) for v in widgets(popup) if kind(v)=='Static')
                assert error in details, details
                buttons = [v for v in widgets(popup) if kind(v)=='Button' and visible(v) and enabled(v)]
                assert len(buttons)==1, state(p)
                click(buttons[0])
                wait(p, lambda: enabled(h) and not dialog(p,h))
                click(control(h,2))
                assert p.wait(timeout=6) != 0
            else:
                wait(p, lambda: (target/'stringripper-cli.exe').exists() and enabled(control(h,1))
                     and not visible(edit) and not dialog(p,h))
                click(control(h,1))
                assert p.wait(timeout=6) == 0
        print('setup', error or 'installed', str(target)[:110], flush=True)
    return target


def inventory(base):
    return {f.relative_to(base).as_posix():hashlib.sha256(f.read_bytes()).hexdigest()
            for f in base.rglob('*') if f.is_file()}


def install_checked(archive, base, parent):
    stem = archive.stem
    suffix = re.fullmatch(r'StringRipper-(\d+\.\d+\.\d+)-windows-x64-files(?:-([a-z0-9]+))?',stem)
    assert suffix
    leaf = suffix[1] + '-' + (suffix[2] or 'files')
    setup = archive.with_name(stem+'-setup.exe')
    sums = archive.with_suffix('.sha256').read_text('ascii').splitlines()
    assert sorted(sums) == sorted(hashlib.sha256(a.read_bytes()).hexdigest()+'  '+a.name for a in [archive,setup])
    assert not (parent/leaf).exists()
    target = installer(setup,base,parent,leaf)
    with ZipFile(archive) as z:
        expected = {name[len(stem)+1:]:hashlib.sha256(z.read(name)).hexdigest() for name in z.namelist()}
    assert inventory(target) == expected
    print(len(expected),'installed payload hashes OK',flush=True)
    return setup,leaf,target,expected

def install_checks(archive, previous, base):
    base.mkdir()
    parent = base/'Übung 雪'/'StringRipper'
    _,_,old,_ = install_checked(previous,base,parent)
    (old/'data').mkdir()
    (old/'data'/'my notes.txt').write_text('garden 123\n',encoding='utf8')
    before = inventory(old)
    setup,leaf,target,expected = install_checked(archive,base,parent)
    assert inventory(old) == before
    for name in ['present','empty','cancel','regular','long']:
        if name == 'present':
            installer(setup,base,parent,leaf,'Already exists')
            assert inventory(target) == expected
        elif name == 'empty':
            other = base/'empty'/leaf
            other.mkdir(parents=True)
            installer(setup,base,other.parent,leaf,'Already exists')
            assert list(other.iterdir()) == []
        elif name == 'cancel':
            installer(setup,base,base/'cancel',leaf,'cancel')
            assert not (base/'cancel').exists()
        elif name == 'regular':
            marker = base/'marker.txt'
            marker.write_bytes(b'local documents only')
            installer(setup,base,marker,leaf,'Use an absolute local path')
            assert marker.read_bytes()==b'local documents only'
        else:
            long = base/('long'*39)
            installer(setup,base,long,leaf,'Choose a shorter path')
            assert not long.exists()
    assert inventory(old)==before and inventory(target)==expected
    print('upgrade, existing target, cancel and invalid path checks passed')
    return target

def waitclass(p, name):
    return wait(p,lambda: next((h for h in windows(p) if kind(h)==name),None))


def status(h):
    return next((label(v) for v in widgets(h) if cid(v)==0 and kind(v)=='Static' and visible(v) and label(v)),'')


def done(p,h,phrase):
    wait(p,lambda: visible(control(h,1017)) and enabled(control(h,1005)) and phrase in status(h))
    print(status(h),flush=True)


def ready_scan():
    time.sleep(.15 + api("GetDoubleClickTime",t.UINT)()/1000)


def press(p,h,item):
    ctl=wait(p,lambda: control(h,item))
    wait(p,lambda: visible(ctl) and enabled(ctl))
    click(ctl)


def picker(p,h,item,paths):
    press(p,h,item)
    dlg=wait(p,lambda: dialog(p))
    wait(p,lambda: enabled(control(dlg,1)))
    def input_field():
        combo=control(dlg,1148)
        if combo:
            found=[v for v in widgets(combo) if kind(v)=='Edit' and visible(v)]
            if found:
                return found[0]
        return next((v for v in widgets(dlg) if kind(v)=='Edit' and visible(v) and cid(v) in (1001,1152)),None)
    box=wait(p,input_field)
    assert owner(box)==p.pid
    enter(box,' '.join('"' + str(path) + '"' for path in paths) if len(paths)>1 else str(paths[0]))
    time.sleep(.3)
    click(control(dlg,1))
    wait(p,lambda: not visible(dlg) and enabled(h))
    print('picker',item,'accepted',len(paths),'paths',flush=True)

def basic(exe,base):
    assert not find(WINDOW,None)
    base.mkdir()
    doc=base/'Garten 雪.txt'
    doc.write_bytes(b'https://a.example.org/rose\nhttps://b.example.org/tulip\n')
    source=base/'Blumen'
    source.mkdir()
    violet=source/'Violett.txt'
    violet.write_bytes(b'https://b.example.org/violet\n')
    with launch(exe,base,doc.name) as p:
        h=waitclass(p,WINDOW)
        done(p,h,'Done. 2 results')
        assert label(control(h,1001))==str(doc)
        search=control(h,1024)
        enter(search,'tulip')
        done(p,h,'1 of 2')
        enter(search,'')
        done(p,h,'Done. 2')
        press(p,h,1049)
        wait(p,lambda: message(control(h,1019),0x1004)==3)
        press(p,h,1049)
        wait(p,lambda: message(control(h,1019),0x1004)==4)
        for id,name in [(1037,'StringRipperDashboard'),(1036,'StringRipperScanSettings'),(1033,'StringRipperWorkspace')]:
            press(p,h,id)
            pane=waitclass(p,name)
            if id==1033:
                enter(control(pane,6001),'Local garden')
                press(p,pane,6002)
                wait(p,lambda: message(control(pane,6000),0x18b)==1)
            assert post(pane,WM_CLOSE,0,0)
            wait(p,lambda: not visible(pane) and enabled(h))
            print(name,'passed',flush=True)
        with launch(exe,source,violet.name) as second:
            assert second.wait(timeout=6)==0
        done(p,h,'Done. 1 result')
        assert label(control(h,1001))==str(violet)
        picker(p,h,1003,[doc,violet])
        wait(p,lambda: '2 paths' in label(control(h,1001)))
        ready_scan()
        press(p,h,1017)
        done(p,h,'Done. 3 results')
        picker(p,h,1100,[source])
        ready_scan()
        press(p,h,1017)
        done(p,h,'Done. 1 result')
        press(p,h,1005)
        wait(p,lambda: visible(control(h,1016)))
        enter(control(h,1016),'violet')
        ready_scan()
        press(p,h,1017)
        done(p,h,'Done. 1 result')
        picker(p,h,1021,[base/'Export 雪.txt'])
        dest=base/'Export 雪.txt'
        wait(p,lambda: dest.exists() and dest.stat().st_size>0)
        assert b'violet' in dest.read_bytes() and b'example.org' not in dest.read_bytes()
        post(h,WM_CLOSE,0,0)
        assert p.wait(timeout=7)==0
    database=exe.parent/'data'/'workspace.sqlite'
    cli=exe.parent/'stringripper-cli.exe'
    out=sp.run([cli,'--db',database,'--open-session','1','--format','json'],cwd=base,check=True,
               capture_output=True,creationflags=sp.CREATE_NO_WINDOW)
    assert {r['value'] for r in json.loads(out.stdout)}=={'https://a.example.org/rose','https://b.example.org/tulip'}
    print('GUI session read via CLI, multi-file and folder scan, export and handoff passed')

def more(exe,base):
    assert not find(WINDOW,None)
    base.mkdir()
    doc=base/'Garten 雪.txt'
    doc.write_bytes(b'https://c.example.org/aloe\nhttps://d.example.org/aster\n')
    db=exe.parent/'data'/'workspace.sqlite'
    if db.exists():
        with sqlite3.connect(db) as con:
            previous=con.execute('select rule from ignore_rules').fetchall()
            assert previous in ([], [('c.example.org',)])
            if not previous:
                con.execute('insert into ignore_rules (pos,rule) values (?,?)',(0,'c.example.org'))
    with launch(exe,base,doc.name) as p:
        h=waitclass(p,WINDOW)
        done(p,h,'hidden by ignore list')
        assert '1 hidden' in status(h) and message(control(h,1019),0x1004)==2
        press(p,h,1049)
        time.sleep(.25)
        assert '1 hidden' in status(h) and message(control(h,1019),0x1004)==2
        filtered=base/'visible-only.txt'
        picker(p,h,1021,[filtered])
        wait(p,lambda: filtered.exists() and filtered.stat().st_size>0)
        data=filtered.read_bytes()
        assert b'd.example.org/aster' in data and b'c.example.org/aloe' not in data, data
        console=sp.run([exe.parent/'stringripper-cli.exe','--file',doc,'--use-ignore','--db',db,
                       '--by-site','--format','list'],cwd=base,capture_output=True,check=True,
                       creationflags=sp.CREATE_NO_WINDOW)
        assert data==console.stdout
        print('ignore under site view and GUI vs CLI filtered export passed')
        press(p,h,1049)
        time.sleep(.25)
        press(p,h,1040)
        done(p,h,'Done. 2')
        table=control(h,1019)
        assert message(table,0x1004)==4
        for key in (0x24,0x28):
            post(table,0x100,key,1)
            post(table,0x101,key,0)
            time.sleep(.25)
        press(p,h,1055)
        ins=waitclass(p,'StringRipperOffsetInspector')
        combo=control(ins,6403)
        assert message(combo,0x146)==3
        for charset in (1,2,0):
            assert message(combo,0x14e,charset)==charset
            message(ins,0x111,6403+(1<<16),combo)
            assert message(combo,0x147)==charset
        post(ins,WM_CLOSE,0,0)
        wait(p,lambda: not visible(ins) and enabled(h))
        print('GUI ignore and inspector modes passed',flush=True)
        press(p,h,1036)
        settings=waitclass(p,'StringRipperScanSettings')
        enter(control(settings,6210),'1')
        press(p,settings,6208)
        wait(p,lambda: not visible(settings) and enabled(h))
        volume=base/'nursery'
        volume.mkdir()
        original=base.parent/'nursery-source.txt'
        block=b'Local garden notes, indigo aster and tulip. Spring.\n'*20000
        with original.open('xb') as f:
            for i in range(24):
                f.write(block)
        assert original.stat().st_size==24*len(block)
        for i in range(26):
            os.link(original,volume/(str(i)+'.txt'))
        with launch(exe,base,volume.name) as other:
            assert other.wait(timeout=6)==0
        wait(p,lambda: visible(control(h,1030)))
        ready_scan()
        press(p,h,1030)
        wait(p,lambda: label(control(h,1030))=='Resume')
        with launch(exe,base,doc.name) as second:
            warning=wait(second,lambda: dialog(second))
            assert any('busy or unavailable' in label(v) for v in widgets(warning) if kind(v)=='Static')
            click(next(v for v in widgets(warning) if kind(v)=='Button' and visible(v)))
            assert second.wait(timeout=6)==2
        assert label(control(h,1001))==str(volume)
        press(p,h,1030)
        wait(p,lambda: label(control(h,1030))=='Pause')
        press(p,h,1030)
        wait(p,lambda: label(control(h,1030))=='Resume')
        press(p,h,1018)
        done(p,h,'stopped')
        ready_scan()
        press(p,h,1017)
        wait(p,lambda: visible(control(h,1018)))
        post(h,WM_CLOSE,0,0)
        assert p.wait(timeout=10)==0
        print('single worker, pause, busy refusal, resume, stop and active close passed',flush=True)


if __name__ == '__main__':
    if not __debug__ or len(sys.argv)!=4:
        sys.exit('usage: python -B tests/windows_desktop.py CURRENT_ZIP PREVIOUS_ZIP NEW_TEST_DIR')
    current,old,root=map(lambda s:Path(s).resolve(),sys.argv[1:])
    if find(WINDOW,None):
        sys.exit('Close the running file window before starting interactive tests.')
    if root.exists() or root.drive.startswith(chr(92)) or not root.parent.is_dir():
        sys.exit('Choose a fresh local test folder on a drive with hard links.')
    api("SetProcessDpiAwarenessContext",t.BOOL,H)(-4)
    root.mkdir()
    target=install_checks(current,old,root/'install')
    exe=target/'StringRipper.exe'
    basic(exe,root/'basic')
    more(exe,root/'extended')
    print('Interactive acceptance passed. Test copies remain in',root)
