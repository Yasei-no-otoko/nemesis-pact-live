#include "table_art.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace art::table {
namespace {
constexpr float tau = 6.283185307f;
constexpr Color gold = rgb(205, 161, 97), gunmetal = rgb(58, 78, 87), dark = rgb(20, 32, 39);
constexpr Color enamel[] = {rgb(64, 124, 119), rgb(109, 88, 146), rgb(151, 106, 67),
                            rgb(58, 110, 145), rgb(142, 84, 121), rgb(136, 130, 79)};
constexpr Color glow[] = {rgb(122, 229, 203), rgb(197, 163, 247), rgb(255, 193, 110),
                          rgb(132, 211, 246), rgb(237, 159, 199), rgb(231, 226, 152)};
Color mix(Color a, Color b, float t) {
    auto channel = [=](int n) {
        int k = (a >> n) & 255, l = (b >> n) & 255;
        return int(k + (l - k) * t);
    };
    return rgb(channel(0), channel(8), channel(16), channel(24));
}
struct XY {
    float x, y;
};
using Contour = std::array<XY, 8>;
Contour outline(float x, float y, float w, float h, float cut) {
    return {{{x + cut, y},
             {x + w - cut, y},
             {x + w, y + cut},
             {x + w, y + h - cut},
             {x + w - cut, y + h},
             {x + cut, y + h},
             {x, y + h - cut},
             {x, y + cut}}};
}
PactVertex v(XY p, float z, Color c) { return {p.x, p.y, z, c}; }
void walls(Draw &d, const Contour &lower, float bottom, const Contour &upper, float top, Color low,
           Color high) {
    for (unsigned i = 0; i < 8; i++) {
        auto j = (i + 1) % 8;
        float dx = upper[j].x - upper[i].x, dy = upper[j].y - upper[i].y;
        float light =
            .16f + .18f * std::max(0.f, (-dy * .71f + dx * .70f) / std::max(.01f, std::hypot(dx, dy)));
        // Reflections from the warm key on the left-facing chamfers and cool fill on the recess.
        Color a = mix(low, rgb(172, 207, 205), light * .36f), b = mix(high, rgb(227, 217, 180), light);
        auto p = v(lower[i], bottom, a), q = v(lower[j], bottom, a), r = v(upper[j], top, b),
             s = v(upper[i], top, b);
        d.tri(p, q, r);
        d.tri(p, r, s);
    }
}
void cap(Draw &d, const Contour &outline, float z, Color center, Color edge) {
    XY mid{};
    for (auto p : outline) {
        mid.x += p.x / 8;
        mid.y += p.y / 8;
    }
    for (unsigned i = 0; i < 8; ++i)
        d.tri(v(mid, z, center), v(outline[i], z, edge), v(outline[(i + 1) % 8], z, edge));
}
void block(Draw &d, float x, float y, float w, float h, float cut, float bottom, float top, Color metal,
           Color face) {
    const float bevel = std::min({w * .16f, h * .16f, 3.f});
    auto profile = outline(x, y, w, h, cut),
         rim = outline(x + bevel, y + bevel, w - 2 * bevel, h - 2 * bevel, std::max(.1f, cut - bevel * .5f));
    walls(d, profile, bottom, profile, top - bevel, metal, metal);
    walls(d, profile, top - bevel, rim, top, metal, face);
    cap(d, rim, top, face, face);
}
void arc(Draw &d, float x, float y, float r, float a, float sweep, float width, Color c, float z,
         int segments) {
    float lx = x + r * std::cos(a), ly = y + r * std::sin(a);
    for (int i = 1; i <= segments; ++i) {
        float theta = a + sweep * i / segments, nx = x + r * std::cos(theta), ny = y + r * std::sin(theta);
        d.line(lx, ly, nx, ny, width, c, z);
        lx = nx;
        ly = ny;
    }
}
// An enamelled ridge with a silvered leading facet. Varying its length, height
// and sweep gives each authored boss a recognizable profile from a seated view.
void vane(Draw &d, float cx, float cy, float a, float inner, float outer, float width, float rootZ,
          float tipZ, float sweep, Color metal, Color enamelColor) {
    float cs = std::cos(a), sn = std::sin(a);
    auto pt = [&](float r, float side, float z, Color c) {
        return PactVertex{cx + cs * r - sn * side, cy + sn * r + cs * side, z, c};
    };
    auto root = pt(inner, 0, rootZ + width * .62f, mix(enamelColor, ivory, .55f));
    auto left = pt(inner, -width, rootZ, metal), right = pt(inner, width, rootZ, metal);
    auto base = pt(outer, sweep, rootZ - 2, metal), tip = pt(outer, sweep, tipZ, enamelColor);
    d.tri(root, tip, left);
    d.tri(root, right, tip);
    d.tri(left, tip, base);
    d.tri(right, base, tip);
    d.tri(root, left, right);
}
void spindle(Draw &d, float x, float y, float z, float radius, float height, int n, float angle, Color gem) {
    for (int i = 0; i < n; i++) {
        float a = tau * i / n + angle, b = tau * (i + 1) / n + angle;
        const float shade = .22f + .66f * (.5f + .5f * std::cos(a + .7f));
        auto l = PactVertex{x + radius * std::cos(a), y + radius * std::sin(a), z, mix(dark, gem, shade)};
        auto r = PactVertex{x + radius * std::cos(b), y + radius * std::sin(b), z, mix(dark, gem, shade)};
        d.tri(l, r, {x, y, z + height, mix(gem, ivory, shade)});
        d.tri(r, l, {x, y, z - radius * .65f, mix(dark, gem, .25f)});
    }
}
void gauge(Draw &d, float cx, float cy, float r, int n, Color c, float z) {
    for (int i = 0; i < n; i++) {
        float a = tau * i / n, cs = std::cos(a), sn = std::sin(a), length = i % 4 == 0 ? 11.f : 4.f;
        d.line(cx + cs * (r - length), cy + sn * (r - length), cx + cs * r, cy + sn * r,
               i % 4 == 0 ? 2.6f : 1.4f, c, z);
    }
}
void board(Draw &d, int stage) {
    // Faceted instrument case. All opaque triangles end at the chamfered
    // outline; the surrounding view belongs to the active XR environment.
    Color paint = enamel[stage], bright = glow[stage];
    auto base = outline(47, 41, 1186, 718, 65);
    auto lower = outline(20, 21, 1240, 758, 64), belt = outline(8, 8, 1264, 784, 60);
    auto waist = outline(13, 13, 1254, 774, 59), crest = outline(5, 5, 1270, 790, 59);
    auto lip = outline(13, 13, 1254, 774, 55), court = outline(32, 32, 1216, 736, 41);
    const auto underside = rgb(30, 42, 51);
    cap(d, base, -103, underside, gunmetal);
    walls(d, base, -103, lower, -80, underside, gunmetal);
    walls(d, lower, -80, belt, -48, rgb(40, 54, 64), rgb(73, 85, 93));
    walls(d, belt, -48, waist, -43, dark, gunmetal);
    walls(d, waist, -43, waist, -37, mix(paint, dark, .30f), bright);
    walls(d, waist, -37, crest, -32, rgb(47, 58, 62), gold);
    walls(d, crest, -32, crest, -17, rgb(65, 67, 64), rgb(135, 119, 93));
    walls(d, crest, -17, lip, -9, rgb(75, 91, 93), rgb(171, 179, 167));
    walls(d, lip, -9, court, -92, gunmetal, mix(paint, dark, .54f));
    cap(d, court, -92, mix(paint, rgb(12, 29, 39), .77f), mix(paint, rgb(15, 23, 32), .88f));
    // The undertray rests on separate insulated feet. Floating it above the
    // environment leaves visible gaps and gives scale to the far-side rim.
    for (float x : {134.f, 1032.f}) {
        for (float y : {62.f, 695.f}) {
            block(d, x, y, 112, 44, 11, -137, -96, rgb(24, 34, 41), rgb(62, 77, 82));
            block(d, x + 14, y + 3, 84, 38, 9, -143, -134, rgb(26, 32, 37), rgb(46, 52, 54));
        }
    }
    // Shoulder modules use stepped armour like the outer ramparts in the
    // original scenery. Their contacts and ribs are below the projectile lane.
    for (int side : {-1, 1})
        for (int end : {-1, 1}) {
            const float x = side < 0 ? 31.f : 1177.f, y = end < 0 ? 141.f : 575.f;
            block(d, x+6, y+6, 60, 70, 12, -92, -27, rgb(23,36,43), gunmetal);
            block(d, x, y, 72, 82, 15, -27, -13, rgb(34, 49, 56), mix(gunmetal, paint, .43f));
            block(d, x + 5, y + 6, 62, 52, 11, -13, -8, rgb(36, 50, 57),
                  mix(paint, rgb(135, 151, 147), .45f));
            // A brushed lid with dark cooling slots and a narrow ceramic insert.
            for (int i = 0; i < 4; ++i)
                d.line(x + 14, y + 16 + i * 8, x + 49, y + 16 + i * 8, 2.8f, dark, -7.6f);
            d.line(x + 57, y + 15, x + 57, y + 46, 3.4f, mix(bright, ivory, .1f), -7.5f);
            block(d, x + 17, y + 61, 39, 14, 3, -13, -10, gunmetal, gold);
            for (float bolt : {11.f, 60.f})
                d.disc(x + bolt, y + 66, 2.4f, rgb(164, 176, 170), -12, 8);
        }
    // Panel seams divide the deck into fitted pieces; the running surface
    // stays visually quiet. Chevron indices mark both pilot approach lanes.
    const Color seam = mix(dark, paint, .21f), insideEdge = mix(dark, paint, .36f);
    for (float y : {117.f, 683.f}) {
        d.line(138, y, 387, y, 1.7f, seam, -84.8f);
        d.line(387, y, 425, y + (y < 400 ? 22 : -22), 1.7f, seam, -84.8f);
        d.line(855, y + (y < 400 ? 22 : -22), 893, y, 1.7f, seam, -84.8f);
        d.line(893, y, 1142, y, 1.7f, seam, -84.8f);
    }
    for (int side : {-1, 1}) {
        float x = 640 + side * 446.f;
        for (int i = 0; i < 4; i++) {
            float y = 341 + i * 38.f;
            d.line(x, y - 4, x - side * 9, y, 2, insideEdge, -84);
            d.line(x - side * 9, y, x, y + 4, 2, insideEdge, -84);
        }
    }
    // Recessed fasteners, machined corner plates and ventilation on both long edges.
    for (float y : {23.f, 777.f}) {
        for (float x : {88.f, 375.f, 905.f, 1192.f}) {
            d.disc(x, y, 6, rgb(27, 37, 40), -8, 8);
            d.disc(x, y, 4.1f, rgb(177, 163, 137), -7, 8);
            d.line(x - 2.4f, y + 1.4f, x + 2.4f, y - 1.4f, 1.5f, dark, -6);
        }
        for (int k : {0, 1, 2, 3}) {
            float x = 180 + k * 277.f;
            for (int i = 0; i < 6; i++)
                d.line(x + i * 9, y - 3, x + i * 9 - 2, y + 3, 2.8f, dark, -7.8f);
        }
    }
    // A second lip at the front catches the key light when viewed from above.
    for (float y : {14.f, 748.f}) {
        for (float x : {62.f, 1064.f}) {
            block(d, x, y, 151, 37, 10, -22, -8, gunmetal, mix(paint, gunmetal, .60f));
            d.line(x + 16, y + 18, x + 114, y + 18, 3, mix(dark, paint, .27f), -7);
            d.line(x + 16, y + 18, x + 48, y + 18, 2.4f, bright, -6);
        }
    }
    // Subtle inlaid circuits are confined to the four perimeter quadrants.
    Color trace = mix(dark, paint, .48f), faint = mix(dark, paint, .25f);
    for (int side : {-1, 1})
        for (int end : {-1, 1}) {
            float x = 640 + side * 568.f, y = 400 + end * 301.f;
            for (int lane = 0; lane < 3; lane++) {
                float px = x - side * lane * 10.f, py = y - end * lane * 9.f;
                d.line(px, py, px, py - end * 51, 1.7f, trace, -25);
                d.line(px, py - end * 51, px - side * 26, py - end * 77, 1.7f, trace, -25);
                d.line(px - side * 26, py - end * 77, px - side * 92, py - end * 77, 1.7f, trace, -25);
                d.ring(px - side * 95, py - end * 77, 3.4f, 1.4f, trace, -25, 8);
            }
        }
    // The signed seal changes with the sector. Low-contrast engraving sits
    // well below incoming projectiles and the sanctuary's luminous perimeter.
    const int points[] = {6, 4, 3, 8, 5, 7};
    int n = points[stage];
    d.ring(640, 400, 178, 3, trace, -82, 96);
    d.ring(640, 400, 166, 1.6f, faint, -82, 96);
    gauge(d, 640, 400, 192, 64, trace, -82);
    for (int i = 0; i < n; i++) {
        float a = tau * i / n - tau * .25f, b = a + tau * .5f / n, c = a + tau / n;
        d.line(640 + std::cos(a) * 124, 400 + std::sin(a) * 124, 640 + std::cos(b) * 68,
               400 + std::sin(b) * 68, 2.3f, trace, -82);
        d.line(640 + std::cos(b) * 68, 400 + std::sin(b) * 68, 640 + std::cos(c) * 124,
               400 + std::sin(c) * 124, 2.3f, trace, -82);
        arc(d, 640, 400, 150, a + .10f, tau / n - .2f, 3, trace, -82, 12);
    }
    d.ring(640, 400, 48, 2, trace, -82, n);
    // The same scale marks serve as bearings from either side of the board.
    for (int i = -10; i <= 10; i++) {
        if (std::abs(i) < 4)
            continue;
        float x = 640 + i * 48.f;
        for (float y : {57.f, 743.f})
            d.line(x, y, x, y + (y < 400 ? 1 : -1) * (i % 2 ? 6.f : 11.f), 2, faint, -81);
    }
}
struct SectorBoards {
    std::array<std::vector<PactVertex>, 6> cached;
    SectorBoards() {
        for (int i = 0; i < 6; ++i) {
            Draw d;
            board(d, i);
            cached[i] = std::move(d.vertices);
        }
    }
};
float edgeDistance(float x, float y, float a) {
    // Stop rays at the instrument bezel, keeping the passthrough area clear.
    float dx = std::cos(a), dy = std::sin(a), l = 1600;
    if (dx > .00001f)
        l = std::min(l, (1250 - x) / dx);
    if (dx < -.00001f)
        l = std::min(l, (30 - x) / dx);
    if (dy > .00001f)
        l = std::min(l, (765 - y) / dy);
    if (dy < -.00001f)
        l = std::min(l, (35 - y) / dy);
    return std::max(l, 0.f);
}
} // namespace
bool inside(float x, float y) {
    if (x < 20 || y < 20 || x > 1260 || y > 780)
        return false;
    return std::min(x, 1280 - x) + std::min(y, 800 - y) > 88;
}
void chassis(Draw &d, int stage, const pact::Simulation *w, float t) {
    static const SectorBoards boards;
    const auto &mesh = boards.cached[stage];
    d.vertices.insert(d.vertices.end(), mesh.begin(), mesh.end());
    // Three port lights mirror encounter progress. A breach turns them amber.
    for (int i = 0; i < 3; ++i) {
        bool active = w && i <= w->wave;
        Color c = active ? (w->broken      ? amber
                            : w->ceasefire ? rgb(201, 184, 255)
                                           : glow[stage])
                         : rgb(61, 77, 82);
        for (float x : {18.f, 1262.f}) {
            float y = 346 + i * 40.f;
            d.line(x, y, x, y + 23, 5, c, -7);
            if (active && i == w->wave)
                d.line(x, y, x, y + 4 + 13 * (.5f + .5f * std::sin(t * 3)), 2.4f, ivory, -6);
        }
    }
}
// A real suspended instrument, not a decal. The 1.4 gold astrolabe art
// remains visible through it; concentric machined rings and supports occupy
// separate heights above the landscape and produce binocular disparity.
void astrolabe(Draw &d,float x,float y,int stage,float clock,bool title,float radius) {
    const Color jewel=glow[stage];
    const float r=title?251.f:radius;
    const int steps=title?112:64;
    auto ring=[&](float rr,float width,float z,float height,Color face,Color edge,float offset) {
        for(int i=0;i<steps;++i){
            // Small radial gaps make the four-dimensional silhouette easy to
            // read while leaving the central flight lane unobstructed.
            if(i%(steps/8)==0)continue;
            const float a=tau*i/steps+offset,b=tau*(i+1)/steps+offset;
            auto v=[&](float r0,float ang,float zz,Color c){return PactVertex{x+r0*std::cos(ang),y+r0*std::sin(ang),zz,c};};
            float ro=rr+width*.5f,ri=rr-width*.5f;
            auto a0=v(ri,a,z,edge),b0=v(ri,b,z,edge),a1=v(ro,a,z,edge),b1=v(ro,b,z,edge);
            auto A=v(ri,a,z+height,face),B=v(ri,b,z+height,face),C=v(ro,a,z+height,mix(face,ivory,.28f)),D=v(ro,b,z+height,mix(face,ivory,.28f));
            d.tri(A,B,D);d.tri(A,D,C);d.tri(a0,A,B);d.tri(a0,B,b0);d.tri(a1,b1,D);d.tri(a1,D,C);
        }
    };
    // Title assembly is tall enough to reveal the gap between the brass bands;
    // combat version is shallower and never masks projectiles or the pilot.
    const float base=title?-27.f:-39.f;
    ring(r, title?7.f:5.f,base, title?9.f:5.f,gold,rgb(72,55,38),0);
    ring(r*.91f,title?5.f:3.f,base+14, title?8.f:5.f,mix(gold,ivory,.32f),rgb(89,69,48),clock*.018f);
    ring(r*.70f,title?4.f:3.f,base+26, title?7.f:4.f,jewel,mix(dark,jewel,.3f),-clock*.03f);
    for(int i=0;i<(title?12:6);++i){
        float a=tau*i/(title?12:6),px=x+std::cos(a)*r,py=y+std::sin(a)*r;
        float s=title?8.f:4.f;
        block(d,px-s*.5f,py-s*.5f,s,s,s*.16f,base-13.f,base+6.f,gunmetal,gold);
        if(title||i%2==0)spindle(d,px,py,base+8.f,s*.45f,title?9.f:4.f,6,a,jewel);
    }
}
void beamCore(Draw &d,const pact::Laser &l) {
    if(!l.active)return;
    const float len=edgeDistance(l.x,l.y,l.angle),cs=std::cos(l.angle),sn=std::sin(l.angle);
    const float half=std::max(1.f,l.width*.14f);
    auto p=[&](float s,float b,float z,Color c){return PactVertex{l.x+cs*s-sn*b,l.y+sn*s+cs*b,z,c};};
    // Narrow luminous triangular prism inside original full-width visual beam.
    const Color rose=rgb(255,128,206),white=rgb(255,244,235);
    auto a=p(0,-half,21,rose),b=p(0,half,21,rose),c=p(0,0,26,white);
    auto A=p(len,-half,21,rose),B=p(len,half,21,rose),C=p(len,0,26,white);
    d.tri(a,A,C);d.tri(a,C,c);d.tri(b,c,C);d.tri(b,C,B);d.tri(a,b,c);d.tri(A,C,B);
}
void contactShadow(Draw &d, float x, float y, float r) {
    // Layered soft silhouette and contact shadow, projected onto the inset deck.
    for (int layer = 0; layer < 3; layer++) {
        float radius = r * (1.08f - layer * .13f), z = landscapeZ + 1.f + layer * .3f;
        Color c = rgb(6, 12, 17, layer == 0 ? 48 : 58);
        for (int i = 0; i < 20; i++) {
            float a = tau * i / 20, b = tau * (i + 1) / 20;
            d.tri({x + 4, y + 7, z, c},
                  {x + 4 + radius * std::cos(a), y + 7 + radius * .70f * std::sin(a), z, c},
                  {x + 4 + radius * std::cos(b), y + 7 + radius * .70f * std::sin(b), z, c});
        }
    }
}
void sanctuary(Draw &d, pact::Zone z, float t, bool occupied) {
    const float r = z.r;
    d.disc(z.x, z.y, r, rgb(73, 169, 135, 43), -14, 64);
    d.ring(z.x, z.y, r + 3, 2.5f, rgb(38, 101, 91), -13, 64);
    d.ring(z.x, z.y, r, 3.5f, occupied ? ivory : mint, -12, 64);
    for (int i = 0; i < 12; i++) {
        float a = i * tau / 12;
        arc(d, z.x, z.y, r - 7, a + .075f, .26f, 2, mix(mint, ivory, .3f), -12, 5);
        float x = z.x + r * std::cos(a), y = z.y + r * std::sin(a);
        block(d, x - 3, y - 3, 6, 6, 1.6f, -12, -5, gunmetal, mint);
    }
    float phase = std::fmod(t * .32f, 1.f);
    d.ring(z.x, z.y, r * (.75f + .2f * phase), 1.7f, rgb(123, 224, 198, int(90 * (1 - phase))), -12, 48);
}
void pilotDrive(Draw &d, const pact::Pilot &p, float clock) {
    float cs = std::cos(p.angle), sn = std::sin(p.angle), speed = std::hypot(p.vx, p.vy);
    auto local = [&](float x, float y, float z, Color c) {
        return PactVertex{p.x + cs * x - sn * y, p.y + sn * x + cs * y, z, c};
    };
    const float trail =
        13 + std::min(speed / 19.f, 19.f) + (p.dash > 0 ? 37.f : 0) + std::sin(clock * 32) * 2;
    for (float y : {-10.f, 10.f}) {
        auto tip = local(-23 - trail, y, 18, rgb(59, 138, 208, 18));
        d.tri(local(-17, y - 4.8f, 18, rgb(50, 154, 224, 92)), tip,
              local(-17, y + 4.8f, 18, rgb(50, 154, 224, 92)));
        d.tri(local(-18, y - 2.8f, 19, ivory), local(-23 - trail * .65f, y, 19, mint),
              local(-18, y + 2.8f, 19, ivory));
    }
    // The raised glazed canopy and countershaded keel remain recognizable
    // from the low viewpoint where the rear hull would obscure a flat marker.
    const auto nose = local(16, 0, 37, mint), left = local(-2, -5.5f, 37, rgb(34, 105, 116)),
               rear = local(-9, 0, 36, gunmetal), right = local(-2, 5.5f, 37, rgb(90, 197, 187));
    const auto ridge = local(0, 0, 45, rgb(208, 250, 230));
    d.tri(nose, left, ridge);
    d.tri(left, rear, ridge);
    d.tri(rear, right, ridge);
    d.tri(right, nose, ridge);
    if (p.inv > 0)
        for (int i = 0; i < 4; i++)
            arc(d, p.x, p.y, 30, tau * i / 4 + clock * .8f, .62f, 2.6f, rgb(133, 224, 231), 16, 8);
    if (p.parry > 0) {
        gauge(d, p.x, p.y, pact::parryRadius - 1, 32, ivory, 21);
        d.ring(p.x, p.y, pact::parryRadius, 3.8f, mint, 21, 48);
    }
    if (p.dash > 0)
        for (float y : {-19.f, 19.f})
            d.tri(local(-12, y - 1.5f, 18, mint), local(-96, y, 11, rgb(83, 217, 219, 18)),
                  local(-12, y + 1.5f, 18, mint));
}
void bossCrown(Draw &d, const pact::Enemy &e, int stage, float t, float scale) {
    const int n[] = {6, 4, 3, 5, 4, 8};
    const Color color = glow[stage];
    float s = scale;
    switch (stage) {
    case 0: // The Notary: six nibs around a jade wax seal.
        for (int i = 0; i < 6; ++i)
            vane(d, e.x, e.y, e.rot + i * tau / 6, 22 * s, 48 * s, 4.5f * s, 42 * s, 53 * s, 0, gold,
                 mix(gold, ivory, .46f));
        spindle(d, e.x, e.y, 54 * s, 13 * s, 17 * s, 6, e.rot, mint);
        break;
    case 1: // The Choir: ranks of resonators at staggered heights.
        for (int i = 0; i < 8; ++i) {
            float a = e.rot + i * tau / 8, x = e.x + std::cos(a) * 33 * s, y = e.y + std::sin(a) * 33 * s;
            block(d, x - 3 * s, y - 4 * s, 6 * s, 8 * s, 1.5f * s, 28 * s, (47 + (i % 3) * 7) * s, gunmetal,
                  mix(color, ivory, .45f));
        }
        break;
    case 2: // The Sovereign: an open three-pointed crown.
        for (int i = 0; i < 3; ++i)
            vane(d, e.x, e.y, e.rot + i * tau / 3, 20 * s, 47 * s, 10 * s, 36 * s, 76 * s, 0, gold, amber);
        break;
    case 3: // The Leviathan: swept dorsal blades.
        for (int i = -1; i <= 1; ++i)
            vane(d, e.x, e.y, e.rot + i * .62f, 12 * s, 57 * s, 7 * s, 28 * s, (73 - std::abs(i) * 15) * s,
                 -19 * s, gunmetal, color);
        break;
    case 4: // The Weaver: four cut prisms surrounding the rose core.
        for (int i = 0; i < 4; ++i) {
            float a = e.rot + i * tau / 4;
            spindle(d, e.x + std::cos(a) * 36 * s, e.y + std::sin(a) * 36 * s, 33 * s, 7 * s, 28 * s, 4, a,
                    color);
        }
        break;
    case 5: // The Unwritten: revolving quills around a pale signature.
        for (int i = 0; i < 8; ++i)
            vane(d, e.x, e.y, e.rot + i * tau / 8, 21 * s, 46 * s, 4 * s, 40 * s, 57 * s, 11 * s, gunmetal,
                 color);
        spindle(d, e.x, e.y, 59 * s, 9 * s, 18 * s, 4, -t * .4f, ivory);
        break;
    }
    // A calibrated dial around the miniature exposes its phase and health from
    // the side. Its segmented shape is distinct from the sanctuary boundary.
    float r = std::max(e.r, 54.f) * scale;
    float ratio = std::clamp(e.hp / std::max(e.maxHp, 1.f), 0.f, 1.f);
    for (int i = 0; i < n[stage]; i++) {
        float base = tau * i / n[stage] - .25f * tau;
        arc(d, e.x, e.y, r, base + .045f, tau / n[stage] - .09f, 4.5f, rgb(43, 58, 64), -12, 12);
        float fraction = std::clamp(ratio * n[stage] - i, 0.f, 1.f);
        if (fraction > .001f)
            arc(d, e.x, e.y, r, base + .045f, (tau / n[stage] - .09f) * fraction, 3.4f, color, -11, 12);
        float a = base + t * .19f;
        float x = e.x + (r * .65f) * std::cos(a), y = e.y + (r * .65f) * std::sin(a);
        d.disc(x, y, 2.4f * scale, color, 48 * scale, 5);
    }
}
void telegraph(Draw &d, const pact::Enemy &e, float t) {
    if (e.tell == pact::Tell::None)
        return;
    if (e.tell == pact::Tell::Ring) {
        float progress = std::clamp(1 - e.tellTime / .75f, 0.f, 1.f);
        float r = 60 + progress * 42;
        for (int i = 0; i < 16; i++)
            arc(d, e.x, e.y, r, tau * i / 16, .21f, 3, amber, 20, 4);
        return;
    }
    bool fan = e.tell == pact::Tell::Fan;
    for (int lane = fan ? -1 : 0; lane <= (fan ? 1 : 0); lane++) {
        float a = e.tellAngle + lane * pact::fanHalfCount(e.phase) * pact::fanStep;
        float L = std::min(edgeDistance(e.x, e.y, a), fan ? 300.f : 1600.f);
        float cs = std::cos(a), sn = std::sin(a), skip = std::fmod(t * 27, 26.f);
        Color c = fan ? amber : rgb(252, 130, 209);
        for (float at = 42 + skip; at < L; at += 26) {
            float end = std::min(L, at + 13);
            d.line(e.x + cs * at, e.y + sn * at, e.x + cs * end, e.y + sn * end, 2.8f, c, 21);
        }
    }
}
void laser(Draw &d, const pact::Laser &l, float t) {
    float L = edgeDistance(l.x, l.y, l.angle), cs = std::cos(l.angle), sn = std::sin(l.angle);
    if (!l.active) {
        for (float at = 0; at < L; at += 25)
            d.line(l.x + cs * at, l.y + sn * at, l.x + cs * std::min(at + 13, L),
                   l.y + sn * std::min(at + 13, L), 2.5f, rgb(239, 139, 206), 24);
        return;
    }
    float x = l.x + cs * L, y = l.y + sn * L;
    d.line(l.x, l.y, x, y, l.width + 5, rgb(250, 78, 168, 96), 25);
    d.line(l.x, l.y, x, y, l.width, rgb(253, 83, 174), 26);
    d.line(l.x, l.y, x, y, l.width * (.24f + .03f * std::sin(t * 45)), ivory, 27);
}
void projectile(Draw &d, const pact::Bullet &b,bool trails) {
    if (!inside(b.x, b.y))
        return;
    float speed = std::max(1.f, std::hypot(b.vx, b.vy)), cs = b.vx / speed, sn = b.vy / speed;
    auto pt = [&](float x, float y, float z, Color c) {
        return PactVertex{b.x + cs * x - sn * y, b.y + sn * x + cs * y, z, c};
    };
    if (b.hostile) {
        float r = b.r * 1.15f;
        // A low-contrast tail conveys the flight direction without inflating
        // the bright pellet's hit radius.
        if(trails)d.tri(pt(-r * 2.9f, 0, 18, rgb(218, 124, 76, 16)), pt(-1, -r * .62f, 19, rgb(234, 147, 83, 100)),
              pt(-1, r * .62f, 19, rgb(234, 147, 83, 100)));
        // Four shaded facets form a luminous brass or copper pellet in stereo.
        Color rim = b.shape ? rgb(249, 187, 63) : rgb(255, 117, 82);
        auto nose = pt(r + 1, 0, 20, rim), left = pt(0, -r, 20, rim), right = pt(0, r, 20, rim),
             tail = pt(-r - 1, 0, 20, rim);
        auto peak = pt(0, 0, 20 + r, ivory);
        d.tri(nose, left, peak);
        d.tri(left, tail, peak);
        auto darkPeak = pt(0, 0, 20 + r, mix(rim, ivory, .46f));
        d.tri(nose, right, darkPeak);
        d.tri(right, tail, darkPeak);
    } else {
        float r = b.reflected ? 4.6f : 2.8f, tail = b.reflected ? 26.f : 17.f;
        Color c = b.reflected ? rgb(116, 255, 196) : rgb(126, 214, 255);
        if(trails)d.tri(pt(-tail, 0, 22, rgb(59, 156, 200, 40)), pt(0, -r, 22, c), pt(0, r, 22, c));
        d.tri(pt(0, -r, 22, c), pt(r + 3, 0, 23, ivory), pt(0, r, 22, c));
        if (b.reflected)
            d.line(b.x - cs * 13, b.y - sn * 13, b.x, b.y, 2.6f, ivory, 24);
    }
}
} // namespace art::table
