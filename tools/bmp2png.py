import struct, zlib, sys

def chunk(t, d):
    return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)

def main(src, dst, maxw=1400):
    d = open(src, 'rb').read()
    off = struct.unpack_from('<I', d, 10)[0]
    w, h = struct.unpack_from('<ii', d, 18)
    bpp = struct.unpack_from('<H', d, 28)[0]
    top_down = h < 0
    h = abs(h)
    step = bpp // 8
    rows = []
    for y in range(h):
        row = d[off + y * w * step: off + (y + 1) * w * step]
        rgb = bytearray(w * 3)
        for x in range(w):
            b, g, r = row[x*step], row[x*step+1], row[x*step+2]
            rgb[x*3] = r; rgb[x*3+1] = g; rgb[x*3+2] = b
        rows.append(bytes(rgb))
    if not top_down:
        rows.reverse()
    # 简单降采样
    scale = 1
    while w // scale > maxw:
        scale += 1
    if scale > 1:
        nw, nh = w // scale, h // scale
        out = []
        for y in range(nh):
            line = bytearray(nw * 3)
            srow = rows[y * scale]
            for x in range(nw):
                sx = x * scale * 3
                line[x*3:sx//scale*0+3] = srow[sx:sx+3]
            out.append(bytes(line))
        rows, w, h = out, nw, nh
    data = zlib.compress(b''.join(b'\x00' + r for r in rows), 6)
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) \
          + chunk(b'IDAT', data) + chunk(b'IEND', b'')
    open(dst, 'wb').write(png)
    print('png', w, h)

main(sys.argv[1], sys.argv[2])
