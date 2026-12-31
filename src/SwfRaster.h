#pragma once
// Frame 1 of an uncompressed SWF's main timeline, drawn into a square straight-alpha RGBA image and fitted to it.
// Engine-free, so the tests drive it. Draws solid fills only: what traced icon SWFs hold.
// shortcut: gradients draw as their first colour and bitmaps, strokes and colour transforms not at all; add them when
// an icon pack needs them.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <libdeflate.h>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace b21teams::swfraster {
struct Point { double x{}, y{}; };
struct Matrix {
    double a{1}, b{}, c{}, d{1}, tx{}, ty{};  // x' = a x + c y + tx, y' = b x + d y + ty
    Point Apply(Point p) const { return {a * p.x + c * p.y + tx, b * p.x + d * p.y + ty}; }
    Matrix Then(const Matrix& outer) const
    {
        return {outer.a * a + outer.c * b, outer.b * a + outer.d * b, outer.a * c + outer.c * d, outer.b * c + outer.d * d,
                outer.a * tx + outer.c * ty + outer.tx, outer.b * tx + outer.d * ty + outer.ty};
    }
};
struct Fill {
    std::array<std::uint8_t, 4> rgba{};
    std::vector<std::array<Point, 2>> edges;  // twips, shape space
};
struct Shape { std::vector<Fill> fills; };  // drawn in order
struct Place { std::uint16_t character{}; Matrix matrix; };
struct Sprite { std::map<std::uint16_t, Place> frame1; };  // by depth

class Bits {
public:
    explicit Bits(std::span<const std::uint8_t> data) : data_(data) {}
    bool Ok() const { return ok_; }
    std::size_t Pos() const { return pos_; }
    void Align() { if (bit_) bit_ = 0, ++pos_; }
    std::uint32_t U(int count)
    {
        std::uint32_t value = 0;
        while (count-- > 0) {
            if (pos_ >= data_.size()) { ok_ = false; return 0; }
            value = (value << 1) | ((data_[pos_] >> (7 - bit_)) & 1);
            if (++bit_ == 8) bit_ = 0, ++pos_;
        }
        return value;
    }
    std::int32_t S(int count)
    {
        if (count == 0) return 0;
        const auto value = U(count);
        return count < 32 && (value >> (count - 1)) & 1 ? static_cast<std::int32_t>(value | (~0u << count)) : static_cast<std::int32_t>(value);
    }
    double Fixed(int count) { return S(count) / 65536.0; }
    std::uint8_t U8() { Align(); return static_cast<std::uint8_t>(U(8)); }
    std::uint16_t U16() { const auto lo = U8(); return static_cast<std::uint16_t>(lo | U8() << 8); }
    std::uint32_t U32() { const std::uint32_t lo = U16(); return lo | static_cast<std::uint32_t>(U16()) << 16; }
    void Skip(std::size_t bytes) { Align(); pos_ += bytes; if (pos_ > data_.size()) ok_ = false; }
    void SkipString() { Align(); while (pos_ < data_.size() && data_[pos_++]) {} }
    Matrix ReadMatrix()
    {
        Align();
        Matrix m;
        if (U(1)) { const int n = static_cast<int>(U(5)); m.a = Fixed(n), m.d = Fixed(n); }
        if (U(1)) { const int n = static_cast<int>(U(5)); m.b = Fixed(n), m.c = Fixed(n); }
        const int n = static_cast<int>(U(5));
        m.tx = S(n), m.ty = S(n);
        Align();
        return m;
    }
    void SkipRect() { Align(); const int n = static_cast<int>(U(5)); U(n * 4); Align(); }

private:
    std::span<const std::uint8_t> data_;
    std::size_t pos_{};
    int bit_{};
    bool ok_{true};
};

namespace detail {
inline std::array<std::uint8_t, 4> ReadColor(Bits& in, bool alpha)
{
    std::array<std::uint8_t, 4> c{in.U8(), in.U8(), in.U8(), 255};
    if (alpha) c[3] = in.U8();
    return c;
}

// The fill style's colour; a gradient gives its first stop, a bitmap nothing.
inline std::optional<std::array<std::uint8_t, 4>> ReadFillStyle(Bits& in, int shapeVersion)
{
    const bool alpha = shapeVersion >= 3;
    const auto type = in.U8();
    if (type == 0x00) return ReadColor(in, alpha);
    if (type == 0x10 || type == 0x12 || type == 0x13) {
        in.ReadMatrix();
        const int count = in.U8() & 0x0F;
        std::optional<std::array<std::uint8_t, 4>> first;
        for (int i = 0; i < count; ++i) {
            in.U8();
            const auto c = ReadColor(in, alpha);
            if (!first) first = c;
        }
        if (type == 0x13) in.U16();
        return first;
    }
    if (type >= 0x40 && type <= 0x43) { in.U16(); in.ReadMatrix(); return std::nullopt; }
    in.Skip(1u << 30);  // unknown style: the rest of the shape cannot be read
    return std::nullopt;
}

inline std::vector<std::optional<std::array<std::uint8_t, 4>>> ReadFillStyles(Bits& in, int version)
{
    std::size_t count = in.U8();
    if (count == 0xFF && version >= 2) count = in.U16();
    std::vector<std::optional<std::array<std::uint8_t, 4>>> styles;
    for (std::size_t i = 0; i < count && in.Ok(); ++i) styles.push_back(ReadFillStyle(in, version));
    return styles;
}

inline void SkipLineStyles(Bits& in, int version)
{
    std::size_t count = in.U8();
    if (count == 0xFF && version >= 2) count = in.U16();
    for (std::size_t i = 0; i < count && in.Ok(); ++i) {
        in.U16();
        if (version < 4) { ReadColor(in, version >= 3); continue; }
        in.U(2);
        const auto join = in.U(2);
        const auto hasFill = in.U(1);
        in.U(11);
        if (join == 2) in.U16();
        if (hasFill) ReadFillStyle(in, version);
        else ReadColor(in, true);
    }
}

inline void AddCurve(std::vector<std::array<Point, 2>>& out, Point a, Point control, Point b)
{
    const double length = std::hypot(control.x - a.x, control.y - a.y) + std::hypot(b.x - control.x, b.y - control.y);
    const int steps = std::clamp(static_cast<int>(length / 40), 1, 16);  // 40 twips = 2 px at the SWF's own size
    Point last = a;
    for (int i = 1; i <= steps; ++i) {
        const double t = static_cast<double>(i) / steps, u = 1 - t;
        const Point next{u * u * a.x + 2 * u * t * control.x + t * t * b.x, u * u * a.y + 2 * u * t * control.y + t * t * b.y};
        out.push_back({last, next});
        last = next;
    }
}
}

// DefineShape 1-4 body after the character id.
inline Shape ReadShape(std::span<const std::uint8_t> body, int version)
{
    Bits in(body);
    in.SkipRect();
    if (version == 4) { in.SkipRect(); in.U8(); }
    Shape shape;
    std::vector<std::optional<std::array<std::uint8_t, 4>>> styles = detail::ReadFillStyles(in, version);
    detail::SkipLineStyles(in, version);
    std::size_t base = 0;  // shape.fills index of styles[0]
    const auto addStyles = [&] {
        base = shape.fills.size();
        for (const auto& style : styles) shape.fills.push_back({style.value_or(std::array<std::uint8_t, 4>{}), {}});
    };
    addStyles();
    in.Align();
    int fillBits = static_cast<int>(in.U(4)), lineBits = static_cast<int>(in.U(4));
    std::uint32_t fill0 = 0, fill1 = 0;
    Point at;
    const auto edge = [&](auto&& add) {
        for (const auto index : {fill0, fill1})
            if (index && index <= styles.size() && styles[index - 1]) add(shape.fills[base + index - 1].edges);
    };
    while (in.Ok()) {
        if (!in.U(1)) {
            const auto flags = in.U(5);
            if (!flags) break;
            if (flags & 0x01) { const int n = static_cast<int>(in.U(5)); at.x = in.S(n), at.y = in.S(n); }
            if (flags & 0x02) fill0 = in.U(fillBits);
            if (flags & 0x04) fill1 = in.U(fillBits);
            if (flags & 0x08) in.U(lineBits);
            if (flags & 0x10) {
                styles = detail::ReadFillStyles(in, version);
                detail::SkipLineStyles(in, version);
                addStyles();
                in.Align();
                fillBits = static_cast<int>(in.U(4)), lineBits = static_cast<int>(in.U(4));
                fill0 = fill1 = 0;
            }
        } else if (in.U(1)) {
            const int n = static_cast<int>(in.U(4)) + 2;
            Point to = at;
            if (in.U(1)) to.x += in.S(n), to.y += in.S(n);
            else if (in.U(1)) to.y += in.S(n);
            else to.x += in.S(n);
            edge([&](auto& edges) { edges.push_back({at, to}); });
            at = to;
        } else {
            const int n = static_cast<int>(in.U(4)) + 2;
            const Point control{at.x + in.S(n), at.y + in.S(n)};
            const Point to{control.x + in.S(n), control.y + in.S(n)};
            edge([&](auto& edges) { detail::AddCurve(edges, at, control, to); });
            at = to;
        }
    }
    std::erase_if(shape.fills, [](const Fill& f) { return f.edges.empty() || f.rgba[3] == 0; });
    return shape;
}

struct Movie {
    std::map<std::uint16_t, Shape> shapes;
    std::map<std::uint16_t, Sprite> sprites;
    Sprite stage;
};

// PlaceObject2/3 and RemoveObject 1/2 up to the first ShowFrame, into `sprite`; DefineSprite recurses.
inline void ReadTimeline(std::span<const std::uint8_t> data, Movie& movie, Sprite& sprite, bool topLevel, int depth = 0)
{
    std::size_t pos = 0;
    bool shown = false;
    while (pos + 2 <= data.size()) {
        const std::uint16_t header = static_cast<std::uint16_t>(data[pos] | data[pos + 1] << 8);
        pos += 2;
        std::size_t length = header & 0x3F;
        const int code = header >> 6;
        if (length == 0x3F) {
            if (pos + 4 > data.size()) return;
            length = data[pos] | data[pos + 1] << 8 | data[pos + 2] << 16 | static_cast<std::size_t>(data[pos + 3]) << 24;
            pos += 4;
        }
        if (pos + length > data.size()) return;
        const auto body = data.subspan(pos, length);
        pos += length;
        if (code == 0) return;
        if (code == 1) shown = true;
        Bits in(body);
        if (topLevel && (code == 2 || code == 22 || code == 32 || code == 83) && body.size() > 2) {
            const int version = code == 2 ? 1 : code == 22 ? 2 : code == 32 ? 3 : 4;
            movie.shapes[in.U16()] = ReadShape(body.subspan(2), version);
        } else if (topLevel && code == 39 && body.size() > 4 && depth < 8) {
            const auto id = in.U16();
            ReadTimeline(body.subspan(4), movie, movie.sprites[id], false, depth + 1);
        } else if (!shown && (code == 26 || code == 70)) {
            const auto flags = in.U8();
            const auto flags2 = code == 70 ? in.U8() : std::uint8_t{};
            const auto at = in.U16();
            if (code == 70 && ((flags2 & 0x08) || ((flags2 & 0x10) && (flags & 0x02)))) in.SkipString();
            auto& place = sprite.frame1[at];
            if (!(flags & 0x01)) place = {};
            if (flags & 0x02) place.character = in.U16();
            if (flags & 0x04) place.matrix = in.ReadMatrix();
        } else if (!shown && (code == 5 || code == 28)) {
            if (code == 5) in.U16();
            sprite.frame1.erase(in.U16());
        }
    }
}

// A "CWS" (zlib) or "FWS" movie as FWS bytes; nothing for an LZMA ("ZWS") or damaged one.
inline std::optional<std::vector<std::uint8_t>> Uncompressed(std::span<const std::uint8_t> swf)
{
    if (swf.size() < 8 || swf[1] != 'W' || swf[2] != 'S') return std::nullopt;
    if (swf[0] == 'F') return std::vector<std::uint8_t>(swf.begin(), swf.end());
    if (swf[0] != 'C') return std::nullopt;
    const std::size_t length = swf[4] | swf[5] << 8 | swf[6] << 16 | static_cast<std::size_t>(swf[7]) << 24;
    if (length < 8 || length > (64u << 20)) return std::nullopt;
    std::vector<std::uint8_t> out(length);
    std::copy_n(swf.begin(), 8, out.begin());
    out[0] = 'F';
    auto* inflater = libdeflate_alloc_decompressor();
    if (!inflater) return std::nullopt;
    std::size_t written = 0;
    const auto result = libdeflate_zlib_decompress(inflater, swf.data() + 8, swf.size() - 8, out.data() + 8, length - 8, &written);
    libdeflate_free_decompressor(inflater);
    if (result != LIBDEFLATE_SUCCESS && result != LIBDEFLATE_SHORT_OUTPUT) return std::nullopt;
    out.resize(8 + written);
    return out;
}

// An "FWS" movie's bytes, whole (its header included).
inline std::optional<std::vector<std::uint8_t>> Render(std::span<const std::uint8_t> swf, int side)
{
    if (swf.size() < 12 || swf[0] != 'F' || swf[1] != 'W' || swf[2] != 'S' || side <= 0) return std::nullopt;
    Bits header(swf.subspan(8));
    header.SkipRect();
    const std::size_t tags = 8 + header.Pos() + 4;
    if (!header.Ok() || tags > swf.size()) return std::nullopt;
    Movie movie;
    ReadTimeline(swf.subspan(tags), movie, movie.stage, true);

    struct Drawn { const Fill* fill; Matrix matrix; };
    std::vector<Drawn> drawn;
    const auto collect = [&](auto&& self, const Sprite& sprite, const Matrix& outer, int depth) -> void {
        for (const auto& [at, place] : sprite.frame1) {
            const auto matrix = place.matrix.Then(outer);
            if (const auto shape = movie.shapes.find(place.character); shape != movie.shapes.end())
                for (const auto& fill : shape->second.fills) drawn.push_back({&fill, matrix});
            else if (const auto child = movie.sprites.find(place.character); child != movie.sprites.end() && depth < 8)
                self(self, child->second, matrix, depth + 1);
        }
    };
    collect(collect, movie.stage, {}, 0);
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const auto& d : drawn)
        for (const auto& e : d.fill->edges)
            for (const auto& p : e) {
                const auto q = d.matrix.Apply(p);
                x0 = std::min(x0, q.x), y0 = std::min(y0, q.y), x1 = std::max(x1, q.x), y1 = std::max(y1, q.y);
            }
    if (drawn.empty() || x1 <= x0 || y1 <= y0) return std::nullopt;

    constexpr int kSub = 4;  // samples per pixel each way
    const int grid = side * kSub;
    const double scale = grid / std::max(x1 - x0, y1 - y0);
    const double offsetX = (grid - (x1 - x0) * scale) / 2 - x0 * scale, offsetY = (grid - (y1 - y0) * scale) / 2 - y0 * scale;
    // Composited per sample, so neighbouring fills share each edge without a see-through seam.
    std::vector<float> samples(std::size_t(grid) * grid * 4);  // premultiplied
    std::vector<std::array<Point, 2>> lines;
    std::vector<double> crossings;
    for (const auto& d : drawn) {
        lines.clear();
        double top = 1e300, bottom = -1e300, left = 1e300, right = -1e300;
        for (const auto& e : d.fill->edges) {
            auto a = d.matrix.Apply(e[0]), b = d.matrix.Apply(e[1]);
            a = {a.x * scale + offsetX, a.y * scale + offsetY}, b = {b.x * scale + offsetX, b.y * scale + offsetY};
            lines.push_back({a, b});
            top = std::min({top, a.y, b.y}), bottom = std::max({bottom, a.y, b.y});
            left = std::min({left, a.x, b.x}), right = std::max({right, a.x, b.x});
        }
        const int row0 = std::max(0, static_cast<int>(std::floor(top))), row1 = std::min(grid - 1, static_cast<int>(std::ceil(bottom)));
        const int col0 = std::max(0, static_cast<int>(std::floor(left))), col1 = std::min(grid - 1, static_cast<int>(std::ceil(right)));
        if (row0 > row1 || col0 > col1) continue;
        const float alpha = d.fill->rgba[3] / 255.0F;
        const std::array<float, 3> color{d.fill->rgba[0] / 255.0F * alpha, d.fill->rgba[1] / 255.0F * alpha, d.fill->rgba[2] / 255.0F * alpha};
        for (int y = row0; y <= row1; ++y) {
            const double sample = y + 0.5;
            crossings.clear();
            for (const auto& [a, b] : lines)
                if ((a.y <= sample) != (b.y <= sample)) crossings.push_back(a.x + (sample - a.y) * (b.x - a.x) / (b.y - a.y));
            std::ranges::sort(crossings);
            for (std::size_t i = 0; i + 1 < crossings.size(); i += 2) {  // even-odd
                const int from = std::max(col0, static_cast<int>(std::ceil(crossings[i] - 0.5)));
                const int to = std::min(col1, static_cast<int>(std::ceil(crossings[i + 1] - 0.5)) - 1);
                for (int x = from; x <= to; ++x) {
                    float* out = &samples[(std::size_t(y) * grid + x) * 4];
                    for (int c = 0; c < 3; ++c) out[c] = color[c] + out[c] * (1 - alpha);
                    out[3] = alpha + out[3] * (1 - alpha);
                }
            }
        }
    }
    std::vector<float> canvas(std::size_t(side) * side * 4);
    for (int y = 0; y < grid; ++y)
        for (int x = 0; x < grid; ++x)
            for (int c = 0; c < 4; ++c)
                canvas[(std::size_t(y / kSub) * side + x / kSub) * 4 + c] += samples[(std::size_t(y) * grid + x) * 4 + c] / (kSub * kSub);
    std::vector<std::uint8_t> pixels(canvas.size());
    for (std::size_t i = 0; i < canvas.size(); i += 4) {
        const float a = canvas[i + 3];
        for (int c = 0; c < 3; ++c) pixels[i + c] = static_cast<std::uint8_t>(a > 0 ? std::lround(std::clamp(canvas[i + c] / a, 0.0F, 1.0F) * 255) : 0);
        pixels[i + 3] = static_cast<std::uint8_t>(std::lround(std::clamp(a, 0.0F, 1.0F) * 255));
    }
    return pixels;
}
}
