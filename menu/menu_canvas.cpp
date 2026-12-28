/* menu_canvas.cpp -- see menu_canvas.h. */
#include "menu_canvas.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "imstb_truetype.h"  /* recomp-ui's vendored Dear ImGui copy of stb_truetype */
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace port_menu {

/* ---- font ---- */
struct Font::Info { stbtt_fontinfo f; };
static const int kPad = 4;            /* SDF margin, units */
static const float kSdfStep = 24.0f;  /* SDF levels per unit of distance */

Font::Font(const unsigned char *data, unsigned size, bool small_caps) : info_(new Info), small_caps_(small_caps) {
    ok_ = data && size > 12 && stbtt_InitFont(&info_->f, data, stbtt_GetFontOffsetForIndex(data, 0));
}
Font::~Font() { delete info_; }

float Font::middle_to_baseline(float size) const {
    if (!ok_) return 0;
    int a, d, gap;
    stbtt_GetFontVMetrics(&info_->f, &a, &d, &gap);
    return (float)(a + d) * 0.5f * stbtt_ScaleForMappingEmToPixels(&info_->f, size);
}

float Font::snapped_baseline(float middle, float size) const {
    if (!ok_) return middle;
    int a, d, gap;
    stbtt_GetFontVMetrics(&info_->f, &a, &d, &gap);
    const float scale = stbtt_ScaleForMappingEmToPixels(&info_->f, size);
    const float up = std::round((float)a * scale), down = std::round((float)-d * scale);
    return std::round(middle - (up + down) * 0.5f) + up;
}

template <class F> float Font::layout(const std::string &text, float size, float spacing, F each) const {
    if (!ok_) return 0;
    float x = 0;
    int before = 0;
    for (char ch : text) {
        int c = (unsigned char)ch;
        const bool small = small_caps_ && c >= 'a' && c <= 'z';
        if (small) c -= 'a' - 'A';
        const float s = small ? size * 0.7f : size;
        const float scale = stbtt_ScaleForMappingEmToPixels(&info_->f, s);
        const int g = stbtt_FindGlyphIndex(&info_->f, c);
        if (before) x += (float)stbtt_GetGlyphKernAdvance(&info_->f, before, g) * scale;
        each(g, s, x);
        int advance, bearing;
        stbtt_GetGlyphHMetrics(&info_->f, g, &advance, &bearing);
        x += (float)advance * scale + spacing;
        before = g;
    }
    return x;
}

float Font::width(const std::string &text, float size, float spacing) const {
    return layout(text, size, spacing, [](int, float, float) {});
}

const Font::Glyph &Font::glyph(int index, float size) const {
    const auto key = std::make_pair(index, (int)std::lround(size * 16));
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second;
    Glyph g{0, 0, 0, 0, {}};
    if (unsigned char *sdf = stbtt_GetGlyphSDF(&info_->f, stbtt_ScaleForMappingEmToPixels(&info_->f, size), index, kPad,
                                               128, kSdfStep, &g.w, &g.h, &g.xoff, &g.yoff)) {
        g.sdf.assign(sdf, sdf + (size_t)g.w * (size_t)g.h);
        stbtt_FreeSDF(sdf, nullptr);
    }
    return cache_.emplace(key, std::move(g)).first->second;
}

/* ---- canvas ---- */
Canvas::Canvas(int width, int height, int pixel)
    : w_(width), h_(height), p_(pixel < 1 ? 1 : pixel), px_((size_t)width * (size_t)height, 0xFF000000u) {}

void Canvas::blend(uint32_t &dst, Color c, float alpha) {
    const unsigned a = (unsigned)(std::min(1.0f, std::max(0.0f, alpha)) * 256.0f);
    uint32_t out = 0xFF000000u;
    for (int s = 0; s <= 16; s += 8) {
        const unsigned d = (dst >> s) & 255, n = (c >> s) & 255;
        out |= ((d * (256 - a) + n * a) >> 8) << s;
    }
    dst = out;
}

float segment_distance(Point p, Point a, Point b) {
    const float dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy;
    float t = len > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len : 0;
    t = std::min(1.0f, std::max(0.0f, t));
    return std::hypot(p.x - a.x - dx * t, p.y - a.y - dy * t);
}

/* ---- paths ---- */
std::vector<Contour> svg_path(const char *d) {
    std::vector<Contour> out;
    Point at{0, 0}, start{0, 0}, control{0, 0};
    char op = 0, before = 0;
    auto number = [&] {
        while (*d == ' ' || *d == ',') ++d;
        char *end;
        const float v = std::strtof(d, &end);
        d = end;
        return v;
    };
    auto to = [&](Point p) { out.back().points.push_back(p); at = p; };
    while (true) {
        while (*d == ' ' || *d == ',') ++d;
        if (!*d) return out;
        if (std::strchr("MmLlHhVvQqTtCcSsZz", *d)) op = *d++;
        const bool relative = op >= 'a';
        const char kind = relative ? (char)(op - 'a' + 'A') : op;
        const Point o = relative ? at : Point{0, 0};
        auto point = [&] { const float x = number(), y = number(); return Point{o.x + x, o.y + y}; };
        if (kind == 'M') {
            out.push_back({{}, false});
            to(start = point());
            op = relative ? 'l' : 'L';  /* more numbers are lines */
        } else if (kind == 'L') {
            to(point());
        } else if (kind == 'H') {
            to({o.x + number(), at.y});
        } else if (kind == 'V') {
            to({at.x, o.y + number()});
        } else if (kind == 'Z') {
            out.back().closed = true;
            at = start;
            op = 0;
        } else if (kind == 'Q' || kind == 'T' || kind == 'C' || kind == 'S') {
            const bool cubic = kind == 'C' || kind == 'S';
            const bool goes_on = cubic ? before == 'C' || before == 'S' : before == 'Q' || before == 'T';
            const Point mirror = goes_on ? Point{2 * at.x - control.x, 2 * at.y - control.y} : at;
            const Point a = at, b = kind == 'S' || kind == 'T' ? mirror : point();
            const Point c = cubic ? point() : b, e = point();
            for (int i = 1; i <= 32; ++i) {
                const float t = (float)i / 32, u = 1 - t;
                if (cubic) to({u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * e.x,
                               u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * e.y});
                else to({u * u * a.x + 2 * u * t * b.x + t * t * e.x, u * u * a.y + 2 * u * t * b.y + t * t * e.y});
            }
            control = c;
        } else {
            return out;  /* not a path this reads */
        }
        before = kind;
    }
}

Path outline(const Path &line, float width) {
    const size_t n = line.size();
    Path left, right;
    for (size_t i = 0; i < n; ++i) {
        /* The corner lies on both edges' offset lines. */
        auto normal = [&](size_t k) {
            const float dx = line[k + 1].x - line[k].x, dy = line[k + 1].y - line[k].y, len = std::hypot(dx, dy);
            return Point{-dy / len, dx / len};
        };
        const Point a = normal(i ? i - 1 : 0), b = normal(i + 1 < n ? i : n - 2);
        const float k = width * 0.5f / (1 + a.x * b.x + a.y * b.y);
        const Point m{(a.x + b.x) * k, (a.y + b.y) * k};
        left.push_back({line[i].x + m.x, line[i].y + m.y});
        right.push_back({line[i].x - m.x, line[i].y - m.y});
    }
    left.insert(left.end(), right.rbegin(), right.rend());
    return left;
}

void Canvas::clear(Color c) { std::fill(px_.begin(), px_.end(), 0xFF000000u | c); }

void Canvas::rect(float x, float y, float w, float h, Color c) {
    each(x, y, x + w, y + h, [&](size_t at, float sx, float sy) {
        const float ax = std::min(sx + 0.5f, x + w) - std::max(sx - 0.5f, x);
        const float ay = std::min(sy + 0.5f, y + h) - std::max(sy - 0.5f, y);
        if (ax > 0 && ay > 0) blend(px_[at], c, ax * ay);
    });
}

void Canvas::frame(float x, float y, float w, float h, float b, Color c) {
    rect(x, y, w, b, c);
    rect(x, y + h - b, w, b, c);
    rect(x, y + b, b, h - 2 * b, c);
    rect(x + w - b, y + b, b, h - 2 * b, c);
}

void Canvas::stroke(const Path &path, bool closed, float width, Color c, float dash, float gap) {
    const size_t n = path.size();
    if (n < 2) return;
    struct Piece { Point a, b; float from, length; };
    std::vector<Piece> pieces, near;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, along = 0;
    for (size_t i = 0; i < n; ++i) {
        const Point p = path[i], q = path[(i + 1) % n];
        x0 = std::min(x0, p.x); x1 = std::max(x1, p.x);
        y0 = std::min(y0, p.y); y1 = std::max(y1, p.y);
        if (i + 1 == n && !closed) break;
        pieces.push_back({p, q, along, std::hypot(q.x - p.x, q.y - p.y)});
        along += pieces.back().length;
    }
    const float reach = width * 0.5f + 1;
    float row = -1e9f;
    each(x0 - width, y0 - width, x1 + width, y1 + width, [&](size_t at, float x, float y) {
        if (y != row) {  /* only the pieces this row can touch */
            row = y;
            near.clear();
            for (const Piece &p : pieces)
                if (std::min(p.a.y, p.b.y) <= y + reach && std::max(p.a.y, p.b.y) >= y - reach) near.push_back(p);
        }
        float d = 1e9f, place = 0;
        for (const Piece &p : near) {
            const float s = segment_distance({x, y}, p.a, p.b);
            if (s >= d) continue;
            d = s;
            if (dash > 0 && p.length > 0) place = p.from + ((x - p.a.x) * (p.b.x - p.a.x) + (y - p.a.y) * (p.b.y - p.a.y)) / p.length;
        }
        float a = width * 0.5f - d + 0.5f;
        if (a <= 0) return;
        if (dash > 0) {
            const float t = std::fmod(place + dash + gap, dash + gap);
            a = std::min(a, 1.0f) * std::min(1.0f, std::max(0.0f, std::max(std::min(t, dash - t), t - dash - gap) + 0.5f));
        }
        blend(px_[at], c, a);
    });
}

void Canvas::rounded(float x, float y, float w, float h, Radii r, Ink fill, float border, Color line) {
    auto cover = [&](float px, float py, float inset) {
        const float l = px - x - inset, t = py - y - inset, right = x + w - inset - px, b = y + h - inset - py;
        const float radius = std::max(0.0f, (t < b ? (l < right ? r.tl : r.tr) : (l < right ? r.bl : r.br)) - inset);
        const float dx = std::min(l, right), dy = std::min(t, b);
        const float d = dx < radius && dy < radius ? radius - std::hypot(radius - dx, radius - dy) : std::min(dx, dy);
        return std::min(1.0f, std::max(0.0f, d + 0.5f));
    };
    each(x, y, x + w, y + h, [&](size_t at, float sx, float sy) {
        const float a = cover(sx, sy, 0);
        if (a <= 0) return;
        blend(px_[at], fill.c, a * fill.a);
        if (border > 0) blend(px_[at], line, a - cover(sx, sy, border));
    });
}

float Canvas::ellipse_cover(float dx, float dy, float rx, float ry) {
    /* Distance to the edge along the gradient: exact enough within a unit of it. */
    const float gx = dx / (rx * rx), gy = dy / (ry * ry), g = std::hypot(gx, gy);
    const float f = dx * gx + dy * gy - 1;
    return g > 0 ? std::min(1.0f, std::max(0.0f, 0.5f - f / (2 * g))) : 1.0f;
}

void Canvas::image(float x, float y, const uint32_t *argb, int w, int h) {
    const int x0 = (int)x / p_, y0 = (int)y / p_;
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
            if (x0 + i >= 0 && x0 + i < w_ && y0 + j >= 0 && y0 + j < h_)
                px_[(size_t)(y0 + j) * (size_t)w_ + (size_t)(x0 + i)] = argb[(size_t)j * (size_t)w + (size_t)i] | 0xFF000000u;
}

void Canvas::ring(float cx, float cy, float r, float width, Color c) {
    const float o = r + width;
    each(cx - o, cy - o, cx + o, cy + o, [&](size_t at, float x, float y) {
        const float a = width * 0.5f - std::fabs(std::hypot(x - cx, y - cy) - r) + 0.5f;
        if (a > 0) blend(px_[at], c, a);
    });
}

void Canvas::text(const Font &font, const std::string &text, float x, float y, float size, Color c, const TextStyle &style, Align align) {
    if (align != Align::Left) x -= font.width(text, size, style.spacing) * (align == Align::Center ? 0.5f : 1.0f);
    const float base = style.snap ? font.snapped_baseline(y, size) : y + font.middle_to_baseline(size);
    font.layout(text, size, style.spacing, [&](int index, float s, float dx) {
        const Font::Glyph &g = font.glyph(index, s);
        if (g.sdf.empty()) return;
        const float gx = x + dx + (float)g.xoff, gy = base + (float)g.yoff;
        const float top = style.slant * (base - gy), bottom = style.slant * (base - gy - (float)g.h);
        each(gx + std::min(0.0f, bottom), gy, gx + (float)g.w + std::max(0.0f, top), gy + (float)g.h, [&](size_t at, float sx, float sy) {
            const float u = sx - gx - 0.5f - style.slant * (base - sy), v = sy - gy - 0.5f;
            const int i = (int)std::floor(u), j = (int)std::floor(v);
            if (i < 0 || j < 0 || i + 1 >= g.w || j + 1 >= g.h) return;
            const float fu = u - (float)i, fv = v - (float)j;
            const unsigned char *p = &g.sdf[(size_t)j * (size_t)g.w + (size_t)i];
            const float level = ((float)p[0] * (1 - fu) + (float)p[1] * fu) * (1 - fv) +
                                ((float)p[g.w] * (1 - fu) + (float)p[g.w + 1] * fu) * fv;
            float a = (level - 128.0f) / kSdfStep + style.embolden * 0.5f + 0.5f;
            if (style.line > 0) a = style.line * 0.5f - std::fabs(a - 0.5f) + 0.5f;
            else if (style.blur > 0) a = 0.5f * std::erfc((0.5f - a) / (style.blur * 1.41421356f));
            if (a > 0) blend(px_[at], c, std::min(1.0f, a) * style.alpha);
        });
    });
}

/* ---- noise: the generator, table layout and curve feTurbulence specifies ---- */
FractalNoise::FractalNoise(long seed, int channel) {
    const long m = 2147483647, a = 16807, q = 127773, r = 2836;
    if (seed <= 0) seed = -(seed % (m - 1)) + 1;
    if (seed > m - 1) seed = m - 1;
    auto next = [&] {
        long v = a * (seed % q) - r * (seed / q);
        if (v <= 0) v += m;
        return seed = v;
    };
    for (int k = 0; k < 4; ++k)
        for (int i = 0; i < N; ++i) {
            float g[2];
            for (float &v : g) v = (float)((next() % (N + N)) - N) / (float)N;
            const float len = std::hypot(g[0], g[1]);
            if (k == channel) { grad_[i][0] = len > 0 ? g[0] / len : 0; grad_[i][1] = len > 0 ? g[1] / len : 0; }
        }
    for (int i = 0; i < N; ++i) lattice_[i] = i;
    for (int i = N - 1; i > 0; --i) std::swap(lattice_[i], lattice_[next() % N]);
    for (int i = 0; i < N + 2; ++i) {
        lattice_[N + i] = lattice_[i];
        grad_[N + i][0] = grad_[i][0];
        grad_[N + i][1] = grad_[i][1];
    }
}

float FractalNoise::at(float x, float y, float fx, float fy, int octaves) const {
    float sum = 0, ratio = 1;
    float vx = x * fx, vy = y * fy;
    auto ease = [](float t) { return t * t * (3 - 2 * t); };
    auto mix = [](float t, float a, float b) { return a + t * (b - a); };
    for (int o = 0; o < octaves; ++o) {
        const float tx = vx + 4096, ty = vy + 4096;
        const int bx = (int)tx, by = (int)ty;
        const float rx = tx - (float)bx, ry = ty - (float)by;
        const int i = lattice_[bx & (N - 1)], j = lattice_[(bx + 1) & (N - 1)];
        const int y0 = by & (N - 1), y1 = (by + 1) & (N - 1);
        auto dot = [&](int l, float px, float py) { return px * grad_[l][0] + py * grad_[l][1]; };
        const float sx = ease(rx);
        const float top = mix(sx, dot(lattice_[i + y0], rx, ry), dot(lattice_[j + y0], rx - 1, ry));
        const float bottom = mix(sx, dot(lattice_[i + y1], rx, ry - 1), dot(lattice_[j + y1], rx - 1, ry - 1));
        sum += mix(ease(ry), top, bottom) / ratio;
        vx *= 2; vy *= 2; ratio *= 2;
    }
    return std::min(1.0f, std::max(0.0f, (sum + 1) * 0.5f));
}

}  // namespace port_menu
