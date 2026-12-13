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
            assert data[:8] == b'\x89PNG\r\n\x1a\n' and struct.unpack('>II', data[16:24]) == (384, 512)
        elif name == 'truncated':
            assert png.read_bytes() == b'previous frame'
        else:
            assert not png.exists()
        assert not list(out.glob('.apb-video-*'))
print('Complete video captures accepted; invalid captures preserve existing output')
