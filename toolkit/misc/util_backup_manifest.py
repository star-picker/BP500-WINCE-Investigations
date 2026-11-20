import os, hashlib, platform, sys
ROOT = r'backup\read-stack'
lines = []
for dirpath, dirnames, filenames in os.walk(ROOT):
    for fn in sorted(filenames):
        if fn == 'MANIFEST.sha256': continue
        p = os.path.join(dirpath, fn)
        rel = os.path.relpath(p, ROOT)
        h = hashlib.sha256(open(p,'rb').read()).hexdigest()
        lines.append('%s  %s' % (h, rel))
open(os.path.join(ROOT,'MANIFEST.sha256'),'w').write('\n'.join(lines)+'\n')
print('files:', len(lines))
import importlib.metadata as md
env = []
env.append('python ' + sys.version.replace('\n',' '))
env.append('platform ' + platform.platform())
for pkg in ['pyusb','libusb','pefile']:
    try: env.append('%s %s' % (pkg, md.version(pkg)))
    except Exception: env.append('%s (not found)' % pkg)
open(os.path.join(ROOT,'ENVIRONMENT.txt'),'w').write('\n'.join(env)+'\n')
print('\n'.join(env))