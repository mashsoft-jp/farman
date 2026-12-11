#!/usr/bin/env python3
"""shots.py [名前 ...] — Web サイト用の静止スクリーンショット (docs/screenshots) を撮る。
撮影ごとに farman を隔離プロファイルで起動し、キーを送って状態を作り、1 枚撮って終了する。
出力は tools/demo-anim/out/shots/<名前>.png (確認後に docs/screenshots へコピーする)。
名前を省略すると全部撮る。前提は README.md を参照。"""
import subprocess, sys, os, time, json, shutil

S = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(S, '..', '..'))
BIN = os.environ.get('FARMAN_BIN', REPO + '/build/farman.app/Contents/MacOS/farman')
OUT = f'{S}/out/shots'
D = '/tmp/farman-demo'
L, R = f'{D}/left', f'{D}/right'
MX, MY, MW, MH = 120, 90, 1200, 700   # メインウィンドウの位置とサイズ (タイトルバー込み)


def profile(lang, left, right, layout='dual', extra=None):
    """隔離プロファイル (out/home-shots) を作って HOME を返す"""
    ver = subprocess.run(['sed', '-n', 's/^project(farman VERSION \\([0-9.]*\\).*/\\1/p', f'{REPO}/CMakeLists.txt'],
                         capture_output=True, text=True).stdout.strip()
    home = f'{S}/out/home-shots'
    shutil.rmtree(home, ignore_errors=True)
    os.makedirs(f'{home}/Library/Preferences/Farman/farman')
    os.makedirs(f'{home}/Library/Application Support')
    cfg = {
        'version': 6,
        'behavior': {
            'language': lang, 'singleInstance': False, 'confirmOnExit': False,
            'autoUpdate': {'channel': 'stable', 'checkOnStartup': False},
            'whatsNewShownVersion': ver, 'showTipsOnStartup': False,
            'computeDirectorySizes': True, 'defaultBookmarksInstalled': True,
            'persistHistory': False, 'progressAutoClose': False, 'defaultDeleteToTrash': True,
            'layoutMode': layout,
        },
        'initialPaths': {'left': {'customPath': left, 'mode': 'custom'},
                         'right': {'customPath': right, 'mode': 'custom'}},
        'themes': {'mode': 'light'},
        'log': {'toFile': False, 'visible': False, 'directory': f'{D}/logs'},
        'window': {'sizeMode': 'custom', 'customSize': {'width': MW, 'height': MH - 32},
                   'positionMode': 'custom', 'customPosition': {'x': MX, 'y': MY}},
    }
    for k, v in (extra or {}).items():
        if isinstance(v, dict):
            cfg.setdefault(k, {}).update(v)
        else:
            cfg[k] = v
    with open(f'{home}/Library/Preferences/Farman/farman/settings.json', 'w') as f:
        json.dump(cfg, f, ensure_ascii=False, indent=2)
    return home


class Ctx:
    def __init__(self, pid):
        self.pid = str(pid)

    def keys(self, *toks, wait=0.45):
        subprocess.run([f'{S}/out/bin/fkey', self.pid, *toks], check=True)
        time.sleep(wait)

    def fit(self, w, h, dy=8):
        """フォーカス中のウィンドウをメインウィンドウ中央に w x h で収める"""
        subprocess.run([f'{S}/out/bin/axwin', self.pid, 'set', str(MX + (MW - w) // 2),
                        str(MY + (MH - h) // 2 + dy), str(w), str(h)], check=True)
        time.sleep(0.4)

    def shot(self, out, front=False):
        subprocess.run([f'{S}/shot.py', self.pid, out] + (['--front'] if front else []),
                       check=True, stdout=subprocess.DEVNULL)


def capture(name, left, right, script=None, layout='dual', lang='ja', extra=None, front=False):
    os.makedirs(OUT, exist_ok=True)
    home = profile(lang, left, right, layout, extra)
    env = dict(os.environ, CFFIXED_USER_HOME=home, HOME=home)
    proc = subprocess.Popen([BIN], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        time.sleep(3.0)
        c = Ctx(proc.pid)
        c.keys('activate', wait=0.8)
        if script:
            script(c)
        time.sleep(0.4)
        c.shot(f'{OUT}/{name}.png', front)
        print('ok', name)
    finally:
        try:
            Ctx(proc.pid).keys('cmd+q', wait=0.8)
        except Exception:
            pass
        if proc.poll() is None:
            proc.terminate()
        proc.wait()


SCENES = {}


def scene(name, left=L, right=f'{R}/backup', **kw):
    def deco(fn):
        SCENES[name] = (fn, left, right, kw)
        return fn
    return deco


# ── メイン / ファイル操作 ─────────────────────
def down(c, n):
    c.keys(*(['down'] * n), wait=0.3)


@scene('01-main-2pane', right=R)
def _(c):
    pass


@scene('02-archive-browsing', left=f'{L}/archives')
def _(c):
    down(c, 1)
    c.keys('return', wait=1.4)      # nested-release.zip の中へ
    down(c, 1)
    c.keys('return', wait=1.4)      # level1
    down(c, 1)
    c.keys('return', wait=1.4)      # level2.zip の中へ


@scene('03-directory-compare', left=f'{L}/documents', right=f'{R}/notes')
def _(c):
    c.keys('equal', wait=1.0)
    c.keys('return', wait=1.5)


@scene('04-shortcut-list', front=True)
def _(c):
    c.keys('shift+slash', wait=1.0)


@scene('06-transfer-confirm', left=f'{L}/documents')
def _(c):
    down(c, 1)
    c.keys('space', 'space', 'space', 'space', wait=0.5)
    c.keys('c', wait=0.9)


@scene('18-delete-confirm', left=f'{L}/documents', right=f'{R}/notes')
def _(c):
    down(c, 1)
    c.keys('space', 'space', wait=0.5)
    c.keys('d', wait=0.9)


@scene('17-bulk-rename', left=f'{L}/images')
def _(c):
    c.keys('cmd+a', wait=0.4)
    c.keys('cmd+r', wait=0.9)
    c.keys('cmd+a', 'text:2026-trip-{n2}-{name}.{ext}', wait=0.8)


@scene('16-search')
def _(c):
    c.keys('f', wait=0.9)
    c.fit(820, 656)
    c.keys('text:project* *.md', wait=0.4)
    c.keys('return', wait=1.4)


@scene('20-properties', left=f'{L}/documents', right=f'{R}/notes')
def _(c):
    down(c, 3)
    c.keys('a', wait=0.9)


@scene('21-archive-create', left=f'{L}/documents')
def _(c):
    down(c, 1)
    c.keys('space', 'space', 'space', 'space', wait=0.5)
    c.keys('p', wait=0.9)


@scene('28-rename', left=f'{L}/documents', right=f'{R}/notes')
def _(c):
    down(c, 3)
    c.keys('r', wait=0.9)


@scene('29-create-dir', left=f'{L}/documents', right=f'{R}/notes')
def _(c):
    c.keys('k', wait=0.9)


@scene('29-create-file', left=f'{L}/documents', right=f'{R}/notes')
def _(c):
    c.keys('n', wait=0.9)


@scene('30-archive-extract', left=f'{L}/archives')
def _(c):
    down(c, 3)
    c.keys('u', wait=0.9)


@scene('24-sort-filter', left=f'{L}/documents', right=f'{R}/notes')
def _(c):
    c.keys('s', wait=0.9)


@scene('31-filter', left=f'{L}/documents', right=f'{R}/notes')
def _(c):
    c.keys('slash', wait=0.6)
    c.keys('text:me', wait=0.8)


@scene('23-history', left=f'{L}/documents', right=f'{R}/notes')
def _(c):
    for n in (1, 2, 3, 4, 5):
        c.keys('backspace', wait=0.6)
        c.keys('home', wait=0.3)
        down(c, n)
        c.keys('return', wait=0.7)
    c.keys('h', wait=0.9)


@scene('22-bookmarks', left=f'{L}/projects/farman-plugin', right=R,
       extra={'bookmarks': [
           {'name': '作業フォルダ', 'path': L, 'isDefault': False},
           {'name': 'ドキュメント', 'path': f'{L}/documents', 'isDefault': False},
           {'name': '画像', 'path': f'{L}/images', 'isDefault': False},
           {'name': 'アーカイブ', 'path': f'{L}/archives', 'isDefault': False},
           {'name': 'プロジェクト', 'path': f'{L}/projects', 'isDefault': False},
           {'name': 'バックアップ', 'path': f'{R}/backup', 'isDefault': False},
           {'name': 'メモ', 'path': f'{R}/notes', 'isDefault': False}]})
def _(c):
    c.keys('cmd+b', wait=0.9)


@scene('14-thumbnail-view', left=f'{L}/images', right=f'{L}/documents')
def _(c):
    c.keys('cmd+3', wait=1.5)


@scene('15-single-pane', left=f'{L}/images', layout='single')
def _(c):
    pass


@scene('34-preview-mode', left=f'{L}/images', layout='preview')
def _(c):
    down(c, 6)
    time.sleep(1.5)


# ── ビュアー ─────────────────────────────
@scene('07-text-viewer', left=f'{L}/projects/farman-plugin', front=True)
def _(c):
    down(c, 2)
    c.keys('v', wait=1.2)


@scene('08-image-viewer', left=f'{L}/images', front=True)
def _(c):
    down(c, 6)
    c.keys('v', wait=1.5)


@scene('09-binary-viewer', left=f'{L}/data', front=True)
def _(c):
    down(c, 1)
    c.keys('v', wait=1.2)


@scene('10-media-viewer', left=f'{L}/images', front=True)
def _(c):
    down(c, 5)
    c.keys('v', wait=1.5)


@scene('11-markdown-viewer', left=f'{L}/documents', front=True)
def _(c):
    down(c, 4)
    c.keys('v', wait=1.5)
    c.keys('cmd+shift+b', wait=0.8)


@scene('12-pdf-viewer', left=f'{L}/documents', front=True)
def _(c):
    down(c, 1)
    c.keys('v', wait=1.8)


@scene('13-csv-viewer', left=f'{L}/data', front=True)
def _(c):
    down(c, 2)
    c.keys('v', wait=1.2)


# ── 設定 ────────────────────────────────
def settings_page(n):
    def fn(c):
        c.keys('cmd+comma', wait=1.2)
        c.fit(1000, 652, dy=-9)
        if n > 1:
            c.keys(f'alt+{n}', wait=0.8)
    return fn


for _n, _name in enumerate(['general', 'behavior', 'appearance', 'plugins', 'viewer', 'archive',
                            'external-apps', 'keybinding'], 1):
    SCENES[f'33-settings-{_name}'] = (settings_page(_n), L, f'{R}/backup', {})


if __name__ == '__main__':
    names = sys.argv[1:] or list(SCENES)
    for n in names:
        fn, left, right, kw = SCENES[n]
        capture(n, left, right, fn, **kw)
