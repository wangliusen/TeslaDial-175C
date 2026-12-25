"""Generate three original OLED loops. Python 3 standard library only."""
from math import atan2, cos, exp, hypot, pi, sin, sqrt, tau
from pathlib import Path
from struct import pack
from zlib import crc32

root = Path(__file__).resolve().parents[1] / "main"


def spectrum(t):
    """Reserve headroom for the RGB565 ordered dither (7, 3, 7)."""
    return round(235*t**2.2), round(250*t**0.85), round(248*t**0.6)


def rings():
    # Three continuous scales sweep in opposite directions. The subpixel
    # edges are sampled once. Animation only changes the light on each rim.
    samples = []
    for y in range(233):
        for x in range(233):
            r = hypot(x-116, y-116)
            angle = (atan2(y-116, x-116)+pi/2)/tau
            for radius, width, turns, offset in ((93, 1.6, 1, 0), (77, 3, -1, .45), (58, 1.15, 2, .66)):
                d = abs(radius-r)
                if d < width+3.2:
                    w = min(1, max(0, width+.45-d))*.85 + .15*exp(-.2*d*d)
                    samples.append((y*233+x, angle-offset, turns, w))
    for i in range(285):
        frame = {}
        for pos, a, turns, w in samples:
            phase = (i*turns/285 - a) % 1
            level = round(255*w*(.046 + .954*max(0, 1-phase*1.52)**1.85))
            if level:
                frame[pos] = level
        yield frame


def delta(previous, current):
    changes = sorted(pos for pos in previous.keys() | current.keys()
                     if previous.get(pos, 0) != current.get(pos, 0))
    out = bytearray()
    i = 0
    while i < len(changes):
        start = end = changes[i]
        i += 1
        while i < len(changes) and changes[i]-end <= 3 and changes[i]//233 == start//233:
            end = changes[i]
            i += 1
        out.extend((start//233, start%233, end-start+1))
        out.extend(current.get(k, 0) for k in range(start, end+1))
    return out


def movie():
    data = bytearray()
    offsets = [0]
    previous = {}
    for i, frame in enumerate(rings()):
        if i == 0:
            first = frame
        data.extend(delta(previous, frame))
        offsets.append(len(data))
        previous = frame
    data.extend(delta(previous, first))
    offsets.append(len(data))
    palette = bytearray()
    for j in range(256):
        r, g, b = spectrum(j/255)
        palette.extend(pack("<I", (r << 20) | (g << 10) | b))
    return palette + pack("<287I", *offsets) + data


def dots(points):
    # Project 3D points in depth order. Encode antialiased disc coverage.
    pixels = {}
    for z, x, y, radius, color in sorted(points):
        scale = 590/(590-z)
        x, y, r = 232.5+x*scale, 232.5+y*scale, radius*scale
        for j in range(int(y-r)-1, int(y+r)+2):
            for k in range(int(x-r)-1, int(x+r)+2):
                coverage = round(15*min(1, max(0, r+.5-hypot(k-x, j-y))))
                if coverage:
                    assert 0 <= j < 466 and 0 <= k < 466
                    pixels[j*466+k] = color*16+coverage
    return pixels


def spans(pixels, max_len):
    start = -1
    values = []
    for pos in sorted(pixels):
        c = pixels[pos]
        if values and (pos != start+len(values) or pos//466 != start//466 or
                       len(values) == max_len or c//16 != values[0]//16):
            yield start, values
            values = []
        if not values:
            start = pos
        values.append(c)
    if values:
        yield start, values


def orbits(t):
    # Two tilted ellipses precess about the perpendicular axis.
    points = []
    for color, tilt in enumerate((.98, -.98)):
        for k in range(32):
            a = 2*t+color*pi-.081*k
            x, y = 166*cos(a), 166*sin(a)
            u, v = x, y*cos(tilt)
            points.append((y*sin(tilt), u*cos(t)-v*sin(t), v*cos(t)+u*sin(t),
                           1.25+6.3*(1-k/32)**2, color))
    pixels = dots(points)
    out = bytearray()
    for base in ((60, 232, 255), (255, 150, 67)):
        for j in range(16):
            r, g, b = (round(c*j/15) for c in base)
            out.extend(pack("<H", (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)))
    end = 0
    for pos, values in spans(pixels, 63):
        gap = pos-end
        while gap > 511:
            out.extend(pack("<H", 511))
            gap -= 511
        n = len(values)
        out.extend(pack("<H", gap | n << 9 | (values[0] >> 4) << 15))
        values.append(0)
        out.extend((values[i] & 15) | ((values[i+1] & 15) << 4) for i in range(0, n, 2))
        end = pos+n
    return out


def helix(t):
    # Two white strands twist around a slowly tilting axis.
    points = []
    for k in range(32):
        y = (k-15.5)*10
        for a in (k*.245+t, k*.245+t+pi):
            x, z = 83*cos(a), 83*sin(a)
            b = .42*sin(t)-.38
            points.append((z, x*cos(b)-y*sin(b), y*cos(b)+x*sin(b), 3.6+.014*z, 0))
    out = bytearray()
    for pos, values in spans(dots(points), 255):
        left, right = (round(values[j]*7/15) for j in (0, -1))
        out.extend(pack("<I", pos | len(values) << 18 | left << 26 | right << 29))
    return out


def bank():
    data = bytearray(b"TDAMOLED83".ljust(16, b"\0"))
    directory = []
    for count, generator in ((240, orbits), (224, helix)):
        for i in range(count):
            frame = generator(tau*i/count)
            directory.append(f"{{{len(data)},{len(frame)},0x{crc32(frame):08x}u}},\n")
            data.extend(frame)
            data.extend(bytes(-len(data) % 4))
    data.extend(bytes(-len(data) % 4096))
    return data, "".join(directory).encode("ascii")


def main():
    paths = [root/name for name in ("movies.bin", "idle83.bin", "idle83.inc")]
    if all(p.exists() and p.stat().st_mtime > Path(__file__).stat().st_mtime for p in paths):
        return
    frames, table = bank()
    for path, data in zip(paths, (movie(), frames, table)):
        temp = path.with_suffix(path.suffix+".tmp")
        temp.write_bytes(data)
        temp.replace(path)
        print(path.name, len(data))


if __name__ == "__main__":
    main()
