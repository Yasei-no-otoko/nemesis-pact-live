"""Generate compact triangle outlines. Pass paths to Barlow Medium and Instrument Serif Regular.
Build-time tools: fontTools and Shapely >=2.1 (GEOS >=3.10). Runtime has no font dependencies.
Sources and licenses: github.com/google/fonts/tree/main/ofl/{barlow,instrumentserif}.
"""
from pathlib import Path
from tempfile import NamedTemporaryFile
import sys
from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTFont
from shapely import Polygon, GeometryCollection, constrained_delaunay_triangles

class Outline(BasePen):
    def __init__(self, glyphs):
        super().__init__(glyphs)
        self.rings = []
    def _moveTo(self, point):
        self.rings.append([point])
    def _lineTo(self, point):
        self.rings[-1].append(point)
    def _curveToOne(self, b, c, d):
        a = self.rings[-1][-1]
        for n in range(1, 6):
            t = n / 5
            self._lineTo(tuple((1-t)**3*x+3*(1-t)**2*t*y+3*(1-t)*t*t*z+t**3*w for x,y,z,w in zip(a,b,c,d)))
    def _qCurveToOne(self, b, c):
        a = self.rings[-1][-1]
        for n in range(1, 5):
            t = n / 4
            self._lineTo(tuple((1-t)**2*x+2*(1-t)*t*y+t*t*z for x,y,z in zip(a,b,c)))
    def _closePath(self):
        pass

def emit_file(name,path,charset=range(32,127)):
    font = TTFont(path)
    chars = font.getBestCmap()
    glyphs = font.getGlyphSet()
    scale = 1024 / font["head"].unitsPerEm
    points, indices, lookup = [], [], {}
    metrics = []
    for ch in charset:
        glyph = glyphs[chars[ch]]
        pen = Outline(glyphs)
        glyph.draw(pen)
        shape = GeometryCollection()
        for ring in pen.rings:
            if len(set(ring)) >= 3:
                shape = shape.symmetric_difference(Polygon(ring).buffer(0))
        start = len(indices)
        for tri in constrained_delaunay_triangles(shape).geoms:
            for x,y in list(tri.exterior.coords)[:3]:
                point = (round(x*scale), -round(y*scale))
                if point not in lookup:
                    lookup[point] = len(points)
                    points.append(point)
                indices.append(lookup[point])
        metrics.append((start, len(indices)-start, round(glyph.width*scale)))
    data = ["// Generated from the OFL font. See build_fonts.py and adjacent license.",
            f"static constexpr int16_t {name}Points[][2] = {{"]
    data += [",".join("{%d,%d}" % p for p in points[i:i+12])+"," for i in range(0,len(points),12)]
    index_type = "uint32_t" if name == "japanese" else "uint16_t"
    data += ["};", f"static constexpr {index_type} {name}Indices[] = {{"]
    data += [",".join(map(str,indices[i:i+24]))+"," for i in range(0,len(indices),24)]
    data += ["};", f"static constexpr Glyph {name}Glyphs[] = {{"]
    data += ["{%d,%d,%d}," % metric for metric in metrics]
    data += ["};"]
    if name == "japanese":
        data += ["static constexpr uint32_t jpCodepoints[] = {"]
        data += [",".join(hex(ch) for ch in charset[i:i+12])+"," for i in range(0,len(charset),12)]
        data += ["};"]
    # Never expose an incomplete atlas to a concurrent native build.
    destination = Path(__file__).parent / (name+".inc")
    content = "\n".join(data+[""])
    if destination.exists() and destination.read_text(encoding="utf-8") == content:
        return
    with NamedTemporaryFile(dir=destination.parent, delete=False) as stream:
        pending = Path(stream.name)
        stream.write(content.encode("utf-8"))
    try:
        pending.replace(destination)
    finally:
        pending.unlink(missing_ok=True)
if __name__ == "__main__":
    emit_file("sans",sys.argv[1])
    emit_file("serif",sys.argv[2])
    if len(sys.argv)>3:
        root = Path(__file__).resolve().parent.parent
        sources = [root/"pact_game.cpp", *root.glob("*.inl"), *root.glob("locale*.cpp"), *root.glob("locale*.inc")]
        chars = sorted({ord(c) for f in sources for c in f.read_text(encoding="utf8") if ord(c)>127})
        emit_file("japanese",sys.argv[3],chars)
