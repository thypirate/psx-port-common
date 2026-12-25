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
#include <utility>
#include <vector>

namespace port_menu {

using Color = uint32_t;  /* 0xRRGGBB */
struct Point { float x, y; };
using Path = std::vector<Point>;

/* A TrueType font held in memory. small_caps draws lower-case letters as
 * capitals at 70% size; embolden widens every stroke by that many units. */
class Font {
public:
    Font(const unsigned char *data, unsigned size);
    ~Font();
    Font(const Font &) = delete;
    Font &operator=(const Font &) = delete;
    bool ok() const { return ok_; }
    float width(const std::string &text, float size) const;
    /* Distance from the middle of a line to its baseline. */
    float middle_to_baseline(float size) const;

private:
    friend class Canvas;
    struct Glyph { int w, h, xoff, yoff; std::vector<unsigned char> sdf; };
    const Glyph &glyph(int index, float size) const;
    template <class F> float layout(const std::string &text, float size, F each) const;
    struct Info;
    Info *info_;
    bool ok_ = false;
    mutable std::map<std::pair<int, int>, Glyph> cache_;
};

enum class Align { Left, Center };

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
    /* Even-odd fill of closed contours; paint gives the colour at a point. */
    template <class P> void fill(const std::vector<Path> &contours, P paint) {
        area(contours, [&](size_t at, float x, float y, float a) { blend(px_[at], paint(x, y), a); });
    }
    void fill(const std::vector<Path> &contours, Color c) {
        fill(contours, [c](float, float) { return c; });
    }
    void stroke(const Path &path, bool closed, float width, Color c);
    void ring(float cx, float cy, float r, float width, Color c);
    /* y is the middle of the line; x the left edge, or the centre. */
    void text(const Font &font, const std::string &text, float x, float y, float size, float embolden, Color c,
              Align align = Align::Left);

    /* One sample of an ARGB picture per picture pixel, top left at x, y. */
    void image(float x, float y, const uint32_t *argb, int w, int h);

private:
    template <class F> void each(float x0, float y0, float x1, float y1, F f);
    template <class F> void area(const std::vector<Path> &contours, F f);
    static void blend(uint32_t &dst, Color c, float alpha);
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
    each(x0, y0, x1, y1, [&](size_t at, float x, float y) {
        bool inside = false;
        float d = 1e9f;
        for (const Path &c : contours)
            for (size_t i = 0; i < c.size(); ++i) {
                const Point a = c[i], b = c[(i + 1) % c.size()];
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
