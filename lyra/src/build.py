"""Builds falcon_fpu_lyra for the Luckfox Lyra (RK3506G2, Cortex-A7, armhf, static). Needs: pip install ziglang==0.17.1
68882 engine: Hatari fpp.c + softfloat (hatari/, subset of commit b7e0eb1d, 2026-12-03, unmodified)
+ engine/ (shim from Falcon_MiSTer tools/falcon_fpu/engine).
  python build.py          ARM binary (falcon_fpu_lyra)
  python build.py host     PC binary (fpe_selftest_host: golden self-test of the engine)"""
import pathlib, subprocess, sys
r = pathlib.Path(__file__).resolve().parent
e, h = r / 'engine', r / 'hatari' / 'src'
inc = ['-I', str(r), '-I', str(e), '-I', str(e / 'shim'), '-I', str(h / 'cpu'), '-I', str(h / 'cpu' / 'softfloat'),
       '-I', str(h / 'includes'), '-I', str(h / 'debug')]
eng = [e / 'fpe_fpp.c', e / 'fpe_shim.c', h / 'cpu' / 'fpp_softfloat.c', h / 'cpu' / 'softfloat' / 'softfloat.c',
       h / 'cpu' / 'softfloat' / 'softfloat_fpsp.c', h / 'cpu' / 'softfloat' / 'softfloat_decimal.c']
zig = [sys.executable, '-m', 'ziglang', 'cc']
if len(sys.argv) > 1 and sys.argv[1] == 'host':
    cmd = zig + ['-std=gnu99', '-O2', '-w', '-fwrapv'] + inc + [str(e / 'fpe_selftest.c')] + [str(s) for s in eng] + ['-lm', '-o', str(r / 'fpe_selftest_host')]
else:
    cmd = zig + ['-target', 'arm-linux-musleabihf', '-mcpu=cortex_a7', '-marm', '-std=gnu99', '-O2', '-fwrapv',
                 '-fno-stack-protector', '-static', '-s', '-w'] + inc + [str(r / 'falcon_fpu_lyra.c')] + [str(s) for s in eng] + ['-lm', '-o', str(r / 'falcon_fpu_lyra')]
print(' '.join(cmd)); subprocess.run(cmd, check=True); print('OK')
