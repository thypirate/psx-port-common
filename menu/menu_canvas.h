/* menu_canvas.h -- paints a low-resolution picture for a port's in-game menu.
 *
 * A look is laid out in design units (1280 x 720 for the Syphon Filter one)
 * and sampled once per picture pixel: with `pixel` 2, one sample of every
 * 2 x 2 block, so the 640 x 360 picture shows the same coarse pixels at any
 * window size once it is scaled up without smoothing. Shapes are evaluated
 * by distance at each sample, with a one-unit soft edge. No graphics API. */
#ifndef PSX_PORT_MENU_CANVAS_H
#define PSX_PORT_MENU_CANVAS_H

#include <cstdint>
#include <map>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace port_menu {

using Color = uint32_t;  /* 0xRRGGBB */
struct Point { float x, y; };
using Path = std::vector<Point>;
struct Ink {  /* a colour and how much of it */
    Color c; float a;
    Ink(Color color, float alpha = 1) : c(color), a(alpha) {}
};

/* An SVG path's `d` (M L H V Q T C S Z, both cases), curves as short lines. */
struct Contour { Path points; bool closed; };
std::vector<Contour> svg_path(const char *d);
/* The area of a line of `width` with square ends and pointed corners. */
Path outline(const Path &line, float width);

/* A TrueType font held in memory. small_caps draws lower-case letters as
 * capitals at 70% size; embolden widens every stroke by that many units. */
class Font {
public:
    Font(const unsigned char *data, unsigned size, bool small_caps = true);
    ~Font();
    Font(const Font &) = delete;
    Font &operator=(const Font &) = delete;
    bool ok() const { return ok_; }
    float width(const std::string &text, float size, float spacing = 0) const;
    /* Distance from the middle of a line to its baseline. */
    float middle_to_baseline(float size) const;
    float snapped_baseline(float middle, float size) const;

private:
    friend class Canvas;
    struct Glyph { int w, h, xoff, yoff; std::vector<unsigned char> sdf; };
    const Glyph &glyph(int index, float size) const;
    template <class F> float layout(const std::string &text, float size, float spacing, F each) const;
    struct Info;
    Info *info_;
    bool ok_ = false, small_caps_;
    mutable std::map<std::pair<int, int>, Glyph> cache_;
};

enum class Align { Left, Center, Right };
struct TextStyle {
    float embolden = 0;
    float slant = 0;    /* x per unit of height: 0.25 is a browser's slanted text */
    float spacing = 0;  /* added after every letter */
    float line = 0;     /* > 0: only the letters' outline, this wide */
    float blur = 0;     /* > 0: a soft shadow of this spread */
    float alpha = 1;
    bool snap = true;   /* the baseline on a whole unit, where a browser puts it */
};

class Canvas {
public:
    Canvas(int width, int height, int pixel);
    int width() const { return w_; }
    int height() const { return h_; }
    std::vector<uint32_t> &pixels() { return px_; }
    const std::vector<uint32_t> &pixels() const { return px_; }

    void clear(Color c);
    void rect(float x, float y, float w, float h, Color c);
    void frame(float x, float y, float w, float h, float border, Color c);
    /* Even-odd fill of closed contours; paint gives the colour (or Ink) at a point. */
    template <class P, class = std::enable_if_t<!std::is_arithmetic<P>::value>> void fill(const std::vector<Path> &contours, P paint) {
        area(contours, [&](size_t at, float x, float y, float a) { const Ink i = paint(x, y); blend(px_[at], i.c, a * i.a); });
    }
    void fill(const std::vector<Path> &contours, Color c) {
        fill(contours, [c](float, float) { return c; });
    }
    /* Round corners and ends. dash > 0: pieces of that length, `gap` apart, with square ends. */
    void stroke(const Path &path, bool closed, float width, Color c, float dash = 0, float gap = 0);
    /* paint(x, y) over a plain box whose edges are whole units. */
    template <class P> void shade(float x, float y, float w, float h, P paint) {
        each(x, y, x + w, y + h, [&](size_t at, float sx, float sy) {
            if (sx < x || sx > x + w || sy < y || sy > y + h) return;
            const Ink i = paint(sx, sy);
            blend(px_[at], i.c, i.a);
        });
    }
    /* A box with its own radius at each corner (clockwise from top left) and
     * a border inside its edge. */
    struct Radii { float tl, tr, br, bl; };
    void rounded(float x, float y, float w, float h, Radii r, Ink fill, float border, Color line);
    /* paint(x, y) over an ellipse. */
    template <class P> void ellipse(float cx, float cy, float rx, float ry, P paint) {
        each(cx - rx, cy - ry, cx + rx, cy + ry, [&](size_t at, float x, float y) {
            const float a = ellipse_cover(x - cx, y - cy, rx, ry);
            if (a <= 0) return;
            const Ink i = paint(x, y);
            blend(px_[at], i.c, a * i.a);
        });
    }
    void ring(float cx, float cy, float r, float width, Color c);
    /* y is the middle of the line; x the left edge, or the centre. */
    void text(const Font &font, const std::string &text, float x, float y, float size, float embolden, Color c,
              Align align = Align::Left) {
        TextStyle style;
        style.embolden = embolden;
        style.snap = false;
        this->text(font, text, x, y, size, c, style, align);
    }
    void text(const Font &font, const std::string &text, float x, float y, float size, Color c, const TextStyle &style,
              Align align = Align::Left);

    /* One sample of an ARGB picture per picture pixel, top left at x, y. */
    void image(float x, float y, const uint32_t *argb, int w, int h);

private:
    template <class F> void each(float x0, float y0, float x1, float y1, F f);
    template <class F> void area(const std::vector<Path> &contours, F f);
    static void blend(uint32_t &dst, Color c, float alpha);
    static float ellipse_cover(float dx, float dy, float rx, float ry);
    int w_, h_, p_;
    std::vector<uint32_t> px_;
};

template <class F> void Canvas::each(float x0, float y0, float x1, float y1, F f) {
    auto lo = [this](float v) { int i = (int)(v / (float)p_); return i < 1 ? 0 : i - 1; };
    const int i0 = lo(x0), j0 = lo(y0);
    for (int j = j0; j < h_ && (float)(j * p_) <= y1 + 1; ++j)
        for (int i = i0; i < w_ && (float)(i * p_) <= x1 + 1; ++i)
            f((size_t)j * (size_t)w_ + (size_t)i, (float)(i * p_) + 0.5f, (float)(j * p_) + 0.5f);
}

float segment_distance(Point p, Point a, Point b);

template <class F> void Canvas::area(const std::vector<Path> &contours, F f) {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const Path &c : contours)
        for (Point p : c) {
            x0 = p.x < x0 ? p.x : x0; x1 = p.x > x1 ? p.x : x1;
            y0 = p.y < y0 ? p.y : y0; y1 = p.y > y1 ? p.y : y1;
        }
    /* An edge more than a unit above or below a row changes nothing there. */
    std::vector<std::pair<Point, Point>> near;
    float row = -1e9f;
    each(x0, y0, x1, y1, [&](size_t at, float x, float y) {
        if (y != row) {
            row = y;
            near.clear();
            for (const Path &c : contours)
                for (size_t i = 0; i < c.size(); ++i) {
                    const Point a = c[i], b = c[(i + 1) % c.size()];
                    if ((a.y < b.y ? a.y : b.y) <= y + 1 && (a.y > b.y ? a.y : b.y) >= y - 1) near.push_back({a, b});
                }
        }
        bool inside = false;
        float d = 1e9f;
        for (const auto &e : near) {
            const Point a = e.first, b = e.second;
            if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) inside = !inside;
            const float s = segment_distance({x, y}, a, b);
            if (s < d) d = s;
        }
        const float alpha = (inside ? d : -d) + 0.5f;
        if (alpha > 0) f(at, x, y, alpha > 1 ? 1.0f : alpha);
    });
}

/* Lattice noise in the form SVG's feTurbulence defines (type fractalNoise),
 * so a surface tuned in an SVG design keeps its pattern here. One channel,
 * 0..1 around 0.5. */
class FractalNoise {
public:
    FractalNoise(long seed, int channel);
    float at(float x, float y, float fx, float fy, int octaves) const;

private:
    enum { N = 256 };
    int lattice_[N + N + 2];
    float grad_[N + N + 2][2];
};

}  // namespace port_menu
#endif
