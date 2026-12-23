# // AI-assisted: P2 最小 V4L2 采集，待人工校验
"""Controlled contrasts in a disposable sim build only. Restore on exit."""
from pathlib import Path
import subprocess

root = Path.cwd()
driver = Path('drivers/video/v4l2_cap.c')
lower = Path('arch/sim/src/sim/sim_camera.c')
app = Path('../apps/examples/bk_camtest/bk_camtest_main.c')
if not (root.parent / '.bkcam-disposable').is_file() or \
        'CONFIG_ARCH="sim"' not in Path('.config').read_text() or \
        'BK_FAULT' not in Path('arch/sim/src/sim/posix/sim_host_v4l2.c').read_text():
    raise SystemExit('Requires the disposable sim:nsh test tree.')

originals = {p: p.read_bytes() for p in (driver, lower, app)}


def replace(path, old, new):
    text = originals[path].decode()
    assert text.count(old) == 1
    path.write_text(text.replace(old, new))


def build():
    subprocess.run(['make', '-j4'], check=True, stdout=subprocess.DEVNULL)


def run(command, expected):
    out = subprocess.run(['./nuttx'], input=command + '\npoweroff\n',
                         capture_output=True, text=True, timeout=15, check=True)
    print(out.stdout)
    assert expected in out.stdout


try:
    # For these packed formats only. This is not a general driver fix.
    replace(driver, 'if (!is_bufsize_sufficient(cmng, buf->length))',
            '''if (buf->memory == V4L2_MEMORY_USERPTR &&
      ((buf->m.userptr & 31) || buf->length <
       get_bufsize(&type_inf->fmt[CAPTURE_FMT_MAIN])))
    {
      return -EINVAL;
    }

  if (!is_bufsize_sufficient(cmng, buf->length))''')
    # Force the existing completion path to report V4L2_BUF_FLAG_ERROR.
    replace(lower, 'priv->capture_cb(0, ret,', 'priv->capture_cb(1, ret,')
    # Simulate a corrupted guard inside an allocated USERPTR block.
    replace(app, 'return guard(cam, b->index);',
            '''if (o->memory == V4L2_MEMORY_USERPTR)
        {
          cam->slots[b->index].data[o->bytes] ^= 1;
        }

      return guard(cam, b->index);''')
    build()
    print('TEST VARIANT ONLY: QBUF validation, error flags, guard corruption')
    run('bk_camtest neg', '[PASS] bk_camtest neg')
    run('bk_camtest neg -f uyvy', '[PASS] bk_camtest neg')
    run('bk_camtest stream -c 3', 'ok=0 error_flags=3 timeouts=0')
    run('bk_camtest single -m userptr', 'guard damaged index=0 offset=0')
    lower.write_bytes(originals[lower])
    app.write_bytes(originals[app])
    replace(driver, '  memcpy(&type_inf->frame_interval,',
            '''  if (parm->parm.capture.timeperframe.denominator == 20)
    {
      return -ENOTTY;
    }

  if (parm->parm.capture.timeperframe.denominator == 21)
    {
      return -EINVAL;
    }

  memcpy(&type_inf->frame_interval,''')
    build()
    print('TEST VARIANT ONLY: S_PARM unsupported or rejected')
    run('bk_camtest single', '[PASS] bk_camtest single')
    run('bk_camtest single -r 20', '[FAIL] bk_camtest single')
    run('bk_camtest single -r 21', 'S_PARM 1/21 rc=-1 errno=22')
finally:
    for path, content in originals.items():
        path.write_bytes(content)
    build()

print('RESTORED BASELINE')
run('bk_camtest single -m userptr', '[PASS] bk_camtest single')
run('bk_camtest neg', '[FAIL] short USERPTR')
