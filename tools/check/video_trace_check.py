"""Video capture integrity checks using local verified ROMs, no golden images."""
import pathlib
import struct
import subprocess
import sys
import tempfile

program, roms, output = sys.argv[1:]
parent = pathlib.Path(output)
parent.mkdir(parents=True, exist_ok=True)
magic = b'APBVID1\0'
band = b'B' + struct.pack('<IHHHHi', 10, 0, 383, 0, 0, 0) + bytes(3 * 8192)
palette = b'P' + struct.pack('<I', 10) + bytes(512)
end = b'E' + struct.pack('<II', 1, 1)
cases = {
    'valid': (magic + band + palette + end, 0),
    'truncated': (magic + band + palette, 1),
    'short_page': (magic + band[:100], 1),
    'missing_lines': (magic + b'B' + struct.pack('<IHHHHi', 10, 1, 383, 0, 0, 0), 1),
    'duplicate_palette': (magic + band + palette + palette + end, 1),
    'bad_count': (magic + band + palette + b'E' + struct.pack('<II', 2, 1), 1),
    'unicode-映像-é': (magic + band + palette + end, 0),
}
def check(condition, what):
    # (Not assert: python -O, or PYTHONOPTIMIZE set, drops asserts, and every picture check passed.)
    if not condition:
        raise RuntimeError(what)


with tempfile.TemporaryDirectory(dir=parent) as folder:
    out = pathlib.Path(folder)
    for name, (content, expected) in cases.items():
        capture = out / f'{name}.capture'
        png = out / f'{name}-10.png'
        capture.write_bytes(content)
        if name == 'truncated':
            png.write_bytes(b'previous frame')
        result = subprocess.run([program, roms, str(capture), str(out / name)],
                                capture_output=True, text=True, errors='replace')
        if result.returncode != expected:
            raise RuntimeError(f'{name}: exit {result.returncode}, expected {expected}: {result.stderr}')
        if not expected:
            data = png.read_bytes()
            check(data[:8] == b'\x89PNG\r\n\x1a\n' and struct.unpack('>II', data[16:24]) == (384, 512),
                  f'{name}: not a 384x512 PNG')
        elif name == 'truncated':
            check(png.read_bytes() == b'previous frame', f'{name}: the earlier picture was replaced')
        else:
            check(not png.exists(), f'{name}: a picture was written from a bad capture')
        check(not list(out.glob('.apb-video-*')), f'{name}: a temporary file was left behind')
print('Complete video captures accepted; invalid captures preserve existing output')
