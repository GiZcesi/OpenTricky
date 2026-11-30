#!/usr/bin/env python3
"""Builds an OpenTricky map package (mods\\maps\\<folder>\\).

From the map's own export (the .snowknife.zip: <map>/Patches.json, Models.json, Textures/...), built
straight for the Xbox from the player's own game (lib/nc_package.py):

    make_package.py --auto <out maps folder> --xbox <disc image, or folder with gari.big> <map>.snowknife.zip

From Slopesmith's "Snowknife - Mod Manager" export (the .snowknife file, a
zip: ModInfo.json + payload/course/data/models/<venue>.*, the PS2 course):

    make_package.py <export.snowknife> <out maps folder> --xsf-donor <retail .xsf>
                    [--meta <Slopesmith.json, or the map's .snowknife.zip>]

or from Snowknife's output already unzipped (the older form):

    make_package.py <ps2 models folder> <src stem> <export folder> <out maps folder>
                    --xsf-donor <retail .xsf> [build_course options]

The course is converted with the stem "custom": the game loads it in place of
the venue the player picks it on (custommaps.c). The map's details come from
Slopesmith.json (--meta, or the export folder's), else from ModInfo.json
(Name, Author, Description, Version). Its preview: "preview", else
"titleImage", else the first of "screenshots", else preview.png; it is
copied into the package as preview.png.
"""
import argparse, json, os, re, shutil, subprocess, sys

here = os.path.dirname(os.path.abspath(__file__))
import tempfile, zipfile


def donor_xsf(path):
    """--xsf-donor: a .xsf, or the game's own gari.big (its gari.xsf taken out, unpacked)."""
    if not path.lower().endswith('.big'):
        return path
    sys.path.insert(0, os.path.join(here, '..', 'lib'))
    from big import entries
    from refpack import unpack
    d = open(path, 'rb').read()
    for n, o, sz in entries(d)[1]:
        if n.lower().endswith('.xsf'):
            b = d[o:o + sz]
            if b[:2] in (b'\x10\xfb', b'\x11\xfb', b'\x90\xfb'):
                b = unpack(b)
            out = os.path.join(tempfile.gettempdir(), 'opentricky_donor.xsf')
            open(out, 'wb').write(b)
            return out
    sys.exit('no .xsf in ' + path)


def safe_folder(name):
    return re.sub(r'[^A-Za-z0-9._-]+', '-', name or '').strip('-') or 'map'


def pick_preview(meta):
    shots = meta.get('screenshots') or []
    if isinstance(shots, str): shots = [shots]
    for p in [meta.get('preview'), meta.get('titleImage')] + list(shots) + ['preview.png', 'MapMedia/title.png', 'MapMedia/screenshot-1.png']:
        if isinstance(p, str) and p and '..' not in p.replace('\\', '/').split('/'):
            yield p.replace('\\', '/')


def write_package(out, meta, read_file, build):
    """build(out_big); meta: Slopesmith.json's fields; read_file(rel) -> bytes or None."""
    os.makedirs(out, exist_ok=True)
    build(os.path.join(out, 'custom.big'))
    pv = None
    for rel in pick_preview(meta):
        b = read_file(rel)
        if b:
            open(os.path.join(out, 'preview.png'), 'wb').write(b)
            pv = rel
            break
    meta = dict(meta)
    if pv: meta['preview'] = 'preview.png'
    else: meta.pop('preview', None)
    with open(os.path.join(out, 'Slopesmith.json'), 'w', encoding='utf-8') as f:
        json.dump(meta, f, indent=2, ensure_ascii=False)
    print('preview:', pv if pv else 'none (the game shows the placeholder)')
    print('package:', out)



def xbox_dir(path):
    """--xbox: the game's files. A folder holding gari.big (or gari.big itself), a folder of the extracted game,
    or the SSX Tricky Xbox disc image (.iso). When the folder given has no gari.big, the disc image OpenTricky is
    set up with (settings.ini [Game] DiscImage) is used. Only ever read."""
    sys.path.insert(0, os.path.join(here, '..', 'lib'))
    from gamedisc import find_disc_from_settings
    p = os.path.dirname(path) if path.lower().endswith('.big') else path
    if os.path.isdir(p) and os.path.isfile(os.path.join(p, 'gari.big')):
        return p
    if os.path.isfile(p) or (os.path.isdir(p) and (os.path.isdir(os.path.join(p, 'data')) or os.path.isdir(os.path.join(p, 'game', 'data')))):
        return p
    disc = find_disc_from_settings(here)
    if disc:
        print('game files: ' + disc)
        return disc
    sys.exit('The game\'s files were not found. Either start OpenTricky once and choose your SSX Tricky disc image\n'
             '(it is remembered in settings.ini), or copy gari.big and snow.big from the game\'s data\\models folder into:\n  ' + path)


def from_export(zpath, maps, xdir):
    """The map's .snowknife.zip -> package, built directly (lib/nc_package.py)."""
    sys.path.insert(0, os.path.join(here, '..', 'lib')); sys.path.insert(0, here)
    import nc_package
    zf = zipfile.ZipFile(zpath)
    pj = [n for n in zf.namelist() if n.lower().endswith('patches.json') and n.count('/') <= 1]
    if not pj:
        sys.exit('not a Slopesmith map export (no Patches.json): ' + zpath)
    root = pj[0][:-len('Patches.json')]
    with tempfile.TemporaryDirectory() as tmp:
        for n in zf.namelist():
            if not n.startswith(root) or n.endswith('/') or '..' in n.split('/'): continue
            dst = os.path.join(tmp, *n[len(root):].split('/'))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, 'wb') as f: f.write(zf.read(n))
        meta = {}
        if os.path.exists(os.path.join(tmp, 'Slopesmith.json')):
            meta = json.load(open(os.path.join(tmp, 'Slopesmith.json'), encoding='utf-8-sig'))
        name = meta.get('level') or root.strip('/') or os.path.basename(zpath).split('.')[0]

        def read_file(rel):
            try: return open(os.path.join(tmp, *rel.split('/')), 'rb').read()
            except OSError: return None

        def build(big):
            rep = {}
            data, _ = nc_package.build_big(tmp, xdir, 'custom', rep)
            open(big, 'wb').write(data)
            print('course built in %ss: %d textures, sky from %s' % (rep.get('seconds'), rep.get('textures', 0), rep.get('sky')))
        write_package(os.path.join(maps, safe_folder(name)), meta, read_file, build)


if len(sys.argv) > 1 and sys.argv[1] == '--auto':
    # convert-map.cmd: --auto <maps> --xbox <game models folder> <dropped files...>: each file's role from its content
    ap = argparse.ArgumentParser()
    ap.add_argument('--auto', required=True); ap.add_argument('--xbox', required=True)
    ap.add_argument('files', nargs='+')
    a = ap.parse_args()
    xdir = xbox_dir(a.xbox)
    pkg = export = None
    for f in a.files:
        if not (os.path.isfile(f) and zipfile.is_zipfile(f)):
            sys.exit('not a Slopesmith export: ' + f)
        n = zipfile.ZipFile(f).namelist()
        if any(re.match(r'(?i)^[^/]*/?patches\.json$', x) for x in n): export = f
        elif any(re.match(r'(?i)^payload/course/data/models/[^/]+\.ssf$', x) for x in n): pkg = f
        else: sys.exit('neither a map export nor a Mod Manager course: ' + f)
    if export:
        from_export(export, a.auto, xdir)
        sys.exit(0)
    if not pkg:
        sys.exit('no map among the files: drop the map\'s .snowknife.zip (Slopesmith export)')
    sys.path.insert(0, os.path.join(here, '..', 'lib')); import nc_package
    donor = os.path.join(tempfile.mkdtemp(), 'gari.big')
    open(donor, 'wb').write(nc_package.CourseFiles(xdir).read('gari'))
    sys.argv = [sys.argv[0], pkg, a.auto, '--xsf-donor', donor]

if len(sys.argv) > 1 and os.path.isfile(sys.argv[1]) and zipfile.is_zipfile(sys.argv[1]):
    # ---- From the Mod Manager export (.snowknife) ----
    ap = argparse.ArgumentParser()
    ap.add_argument('package'); ap.add_argument('maps')
    ap.add_argument('--xsf-donor', required=True)
    ap.add_argument('--meta')
    args, extra = ap.parse_known_args()
    zf = zipfile.ZipFile(args.package)
    names = zf.namelist()
    models = [n for n in names if re.match(r'(?i)^payload/course/data/models/[^/]+$', n)]
    ssf = [n for n in models if n.lower().endswith('.ssf')]
    if not ssf:
        sys.exit('not a Mod Manager course package: no payload/course/data/models/<venue>.ssf in ' + args.package)
    stem = os.path.basename(ssf[0])[:-4]
    info = {}
    if 'ModInfo.json' in names:
        info = json.loads(zf.read('ModInfo.json').decode('utf-8-sig'))
    meta, media = {}, None
    if args.meta and args.meta.lower().endswith('.json'):
        meta = json.load(open(args.meta, encoding='utf-8-sig'))
        media = os.path.dirname(os.path.abspath(args.meta))
    elif args.meta:
        mz = zipfile.ZipFile(args.meta)
        js = [n for n in mz.namelist() if n.lower().endswith('/slopesmith.json') or n.lower() == 'slopesmith.json']
        if js:
            meta = json.loads(mz.read(js[0]).decode('utf-8-sig'))
            media = (mz, js[0][:-len('Slopesmith.json')])
    if not meta:
        meta = {'level': info.get('Name'), 'title': info.get('Name'), 'author': info.get('Author'),
                'description': info.get('Description'), 'version': info.get('Version')}
        meta = {k: v for k, v in meta.items() if v and v != 'Unknown'}

    def read_file(rel):
        try:
            if isinstance(media, tuple): return media[0].read(media[1] + rel)
            if media: return open(os.path.join(media, rel), 'rb').read()
            return zf.read(rel)
        except (KeyError, OSError):
            return None

    with tempfile.TemporaryDirectory() as tmp:
        for n in models:
            open(os.path.join(tmp, os.path.basename(n)), 'wb').write(zf.read(n))

        def build(big):
            subprocess.check_call([sys.executable, os.path.join(here, 'build_course.py'), tmp, stem, 'custom', big,
                                   '--xsf-donor', donor_xsf(args.xsf_donor)] + extra)
        write_package(os.path.join(args.maps, safe_folder(meta.get('level') or info.get('Name'))), meta, read_file, build)
    sys.exit(0)

# ---- From Snowknife's output, unzipped (the older form) ----
ap = argparse.ArgumentParser()
ap.add_argument('src_dir'); ap.add_argument('src'); ap.add_argument('export'); ap.add_argument('maps')
ap.add_argument('--xsf-donor', required=True)
args, extra = ap.parse_known_args()

meta = {}
jp = os.path.join(args.export, 'Slopesmith.json')
if os.path.exists(jp):
    with open(jp, encoding='utf-8-sig') as f:
        meta = json.load(f)
name = meta.get('level') or os.path.basename(os.path.normpath(args.export))


def build_old(big):
    subprocess.check_call([sys.executable, os.path.join(here, 'build_course.py'), args.src_dir, args.src, 'custom',
                           big, '--xsf-donor', donor_xsf(args.xsf_donor)] + extra)


def read_old(rel):
    try: return open(os.path.join(args.export, rel), 'rb').read()
    except OSError: return None


write_package(os.path.join(args.maps, safe_folder(name)), meta, read_old, build_old)
