#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace b21teams::portraitstyle {
inline constexpr int kSide = 128;

enum class Style : std::uint8_t { Realistic, Cartoon, HudTint, Silhouette, Greyscale };
enum class Shape : std::uint8_t { Square, Circle, Rounded };
// A rounded square's corner radius as a fraction of the side; the HUD movie draws its tiles with the same radius.
inline constexpr float kRoundedCorner = .15F;

struct Look {
    Style style{Style::Realistic};
    Shape shape{Shape::Square};
    bool operator==(const Look&) const = default;
};

inline Style ParseStyle(std::string_view value)
{
    if (value == "cartoon") return Style::Cartoon;
    if (value == "hudtint") return Style::HudTint;
    if (value == "silhouette") return Style::Silhouette;
    if (value == "greyscale") return Style::Greyscale;
    return Style::Realistic;
}

inline Shape ParseShape(std::string_view value)
{
    if (value == "circle") return Shape::Circle;
    if (value == "rounded") return Shape::Rounded;
    return Shape::Square;
}

// The HUD movie draws each portrait's tile, background, shadow and border from this name.
inline const char* ShapeName(Shape shape)
{
    return shape == Shape::Circle ? "circle" : shape == Shape::Rounded ? "rounded" : "square";
}

// sCompanionPortraitFraming. A capture setting: changing it draws the model again rather than restyling.
enum class Framing : std::uint8_t { Shoulders, Headshot };

inline Framing ParseFraming(std::string_view value)
{
    return value == "headshot" ? Framing::Headshot : Framing::Shoulders;
}

// The sphere the portrait camera frames: `radius` around the head bone raised by `lift`, or around the body's bound
// without a head. Head and shoulders is max(head x 2, body x 0.4): less crops the face.
// A headshot frames about chin to crown: a human's HEAD bone is at the base of the skull.
struct Frame {
    float radius{};
    float lift{};
};

inline Frame FrameFor(Framing framing, bool head, float headRadius, float bodyRadius)
{
    constexpr float smallest = 8;
    if (!head) return {std::max(bodyRadius, smallest), 0};
    if (framing == Framing::Headshot) {
        const float radius = std::max(bodyRadius * .19F, smallest);
        return {radius, radius * .15F};
    }
    return {std::max({headRadius * 2, bodyRadius * .4F, smallest}), 0};
}

// bCompanionPortraitFaceCamera turns the clone's neck, head and eyes to their bind pose, which looks along the
// clone's +Y, at the camera. Rotations are raw NiMatrix3 entries: row r is where the bone's axis r points, and FO4
// composes them as world = local x parent.
using Rotation = std::array<std::array<float, 3>, 3>;
// Past this a neck or head is bent (sitting, leaning, downed): it turns only this far toward the camera.
inline constexpr float kMostTurn = 1.2F;

inline Rotation Multiply(const Rotation& a, const Rotation& b)
{
    Rotation result{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            for (int k = 0; k < 3; ++k) result[r][c] += a[r][k] * b[k][c];
    return result;
}

inline Rotation Transpose(const Rotation& m)
{
    return {{{m[0][0], m[1][0], m[2][0]}, {m[0][1], m[1][1], m[2][1]}, {m[0][2], m[1][2], m[2][2]}}};
}

// Radians from `a` to `b`.
inline float AngleBetween(const Rotation& a, const Rotation& b)
{
    const auto delta = Multiply(Transpose(a), b);
    return std::acos(std::clamp((delta[0][0] + delta[1][1] + delta[2][2] - 1) / 2, -1.0F, 1.0F));
}

// A bone's bind-pose world rotation: the skin's inverse bind (skin space to bone space) undone, under its shape.
inline Rotation RestWorld(const Rotation& inverseBind, const Rotation& shapeWorld)
{
    return Multiply(Transpose(inverseBind), shapeWorld);
}

// The local rotation that puts a bone at `world` under a parent at `parent`.
inline Rotation LocalFor(const Rotation& world, const Rotation& parent)
{
    return Multiply(world, Transpose(parent));
}

// `current` turned toward `target` by at most `limit` radians. Opposite rotations have no one axis to turn about
// and stay as they are.
inline Rotation TurnToward(const Rotation& current, const Rotation& target, float limit)
{
    const auto delta = Multiply(Transpose(current), target);
    const float angle = std::acos(std::clamp((delta[0][0] + delta[1][1] + delta[2][2] - 1) / 2, -1.0F, 1.0F));
    if (angle <= limit) return target;
    const float sine = std::sin(angle);
    if (sine < 1e-4F) return current;
    const std::array axis{(delta[2][1] - delta[1][2]) / (2 * sine), (delta[0][2] - delta[2][0]) / (2 * sine),
                          (delta[1][0] - delta[0][1]) / (2 * sine)};
    const float c = std::cos(limit), s = std::sin(limit), t = 1 - c;
    const auto [x, y, z] = axis;
    const Rotation partial{{{t * x * x + c, t * x * y - s * z, t * x * z + s * y},
                            {t * x * y + s * z, t * y * y + c, t * y * z - s * x},
                            {t * x * z - s * y, t * y * z + s * x, t * z * z + c}}};
    return Multiply(current, partial);
}

// sCompanionPortraitBackground: the tile behind a portrait. The HUD movie draws it from these names.
enum class Background : std::uint8_t { None, Grey, Hud, SolidGrey, SolidHud };
inline constexpr std::array<const char*, 5> kBackgroundNames{"none", "grey", "hud", "solidgrey", "solidhud"};

inline Background ParseBackground(std::string_view value)
{
    for (std::size_t i = 0; i < kBackgroundNames.size(); ++i)
        if (value == kBackgroundNames[i]) return static_cast<Background>(i);
    return Background::None;
}

inline const char* BackgroundName(Background background)
{
    return kBackgroundNames[static_cast<std::size_t>(background)];
}

// A model is drawn only once it and what it wears have stayed the same this long: just loaded or changed, its parts and
// textures are still streaming in.
struct Settled {
    using Time = std::chrono::steady_clock::time_point;
    std::uintptr_t model{};
    std::uint64_t appearance{};
    Time since{};

    bool Step(std::uintptr_t nextModel, std::uint64_t nextAppearance, Time now)
    {
        if (model != nextModel || appearance != nextAppearance) *this = {nextModel, nextAppearance, now};
        return now - since >= std::chrono::seconds(3);
    }
};

// HUD Tint, Silhouette and Greyscale are drawn in greys; the HUD tints the first two with the row colour.
inline bool Tinted(Style style)
{
    return style == Style::HudTint || style == Style::Silhouette || style == Style::Greyscale;
}

inline bool HudColoured(Style style)
{
    return style == Style::HudTint || style == Style::Silhouette;
}

namespace detail {
inline std::size_t At(int x, int y)
{
    return (std::size_t(y) * kSide + x) * 4;
}

inline float Luma(const std::array<float, 3>& rgb)
{
    return .299F * rgb[0] + .587F * rgb[1] + .114F * rgb[2];
}

// Kuwahara filter: each pixel takes the mean of whichever of its four corner windows varies least. It flattens
// texture (rust, scratches, chrome noise) into even regions while keeping the edges between them sharp, which is
// what cel bands and ink need. Only the subject's own pixels are sampled, so the background never bleeds in.
inline std::vector<std::array<float, 3>> Smoothed(std::span<const std::uint8_t> rgba)
{
    constexpr int radius = 3;
    std::vector<std::array<float, 3>> colour(std::size_t(kSide) * kSide), next(colour.size());
    std::vector<std::uint8_t> solid(colour.size());
    for (std::size_t i = 0; i < colour.size(); ++i) {
        solid[i] = rgba[i * 4 + 3] >= 128;
        for (int c = 0; c < 3; ++c) colour[i][c] = rgba[i * 4 + c] / 255.0F;
    }
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < kSide; ++y)
            for (int x = 0; x < kSide; ++x) {
                const auto i = std::size_t(y) * kSide + x;
                next[i] = colour[i];
                if (!solid[i]) continue;
                float best = 1e9F;
                for (const auto [qx, qy] : {std::pair{-1, -1}, std::pair{1, -1}, std::pair{-1, 1}, std::pair{1, 1}}) {
                    std::array<float, 3> sum{};
                    float lumaSum = 0, lumaSquares = 0;
                    int count = 0;
                    for (int dy = 0; dy <= radius; ++dy)
                        for (int dx = 0; dx <= radius; ++dx) {
                            const int sx = x + qx * dx, sy = y + qy * dy;
                            if (sx < 0 || sy < 0 || sx >= kSide || sy >= kSide) continue;
                            const auto j = std::size_t(sy) * kSide + sx;
                            if (!solid[j]) continue;
                            const float luma = Luma(colour[j]);
                            for (int c = 0; c < 3; ++c) sum[c] += colour[j][c];
                            lumaSum += luma;
                            lumaSquares += luma * luma;
                            ++count;
                        }
                    if (count < (radius + 1) * (radius + 1) / 2) continue;
                    const float mean = lumaSum / count, variance = lumaSquares / count - mean * mean;
                    if (variance < best) {
                        best = variance;
                        for (int c = 0; c < 3; ++c) next[i][c] = sum[c] / count;
                    }
                }
            }
        colour.swap(next);
    }
    return colour;
}

// The subject's own brightness range (5th to 95th percentile), so a dim or high-key capture still spreads over
// every band.
struct Levels {
    float low{0}, high{1};
    float operator()(float luma) const { return std::clamp((luma - low) / std::max(high - low, .05F), 0.0F, 1.0F); }
};

// Cel bands keep hue and lift saturation a little. Near-greys go fully grey and
// the hue ratio is capped, so noise in dark texture does not turn into coloured specks.
inline std::array<float, 3> Banded(const std::array<float, 3>& rgb, int band)
{
    constexpr std::array targets{.28F, .52F, .76F, .97F};
    const float target = targets[std::clamp(band, 0, 3)];
    const float luma = Luma(rgb), spread = std::max({rgb[0], rgb[1], rgb[2]}) - std::min({rgb[0], rgb[1], rgb[2]});
    const float chroma = spread < .06F ? 0 : 1.2F;
    std::array<float, 3> result{};
    for (int c = 0; c < 3; ++c) {
        const float tone = luma > .02F ? std::min(rgb[c] / luma, 2.5F) : 1;
        result[c] = std::clamp(target * (1 + (tone - 1) * chroma), 0.0F, 1.0F);
    }
    return result;
}
}

// Restyles a kSide x kSide straight-alpha RGBA portrait in place. Every style keeps the drawing inside the
// subject (and the shape): outlines are inner strokes, so a circle's cut also gets one.
inline void Apply(std::span<std::uint8_t> rgba, const Look& look)
{
    using detail::At;
    if (rgba.size() != std::size_t(kSide) * kSide * 4) return;
    if (look.shape != Shape::Square) {
        // Pixel coverage from the distance in from the edge: a circle is a rounded square whose corners meet. A
        // rounded square's straight sides stay solid; the circle keeps a softer rim.
        constexpr float half = kSide / 2.0F;
        const bool circle = look.shape == Shape::Circle;
        const float corner = circle ? half : kSide * kRoundedCorner, soften = circle ? 0 : .5F;
        for (int y = 0; y < kSide; ++y)
            for (int x = 0; x < kSide; ++x) {
                const float dx = std::max(std::abs(x + .5F - half) - (half - corner), 0.0F);
                const float dy = std::max(std::abs(y + .5F - half) - (half - corner), 0.0F);
                const float inside = std::clamp(corner - std::hypot(dx, dy) + soften, 0.0F, 1.0F);
                auto& alpha = rgba[At(x, y) + 3];
                alpha = static_cast<std::uint8_t>(std::lround(alpha * inside));
            }
    }
    if (look.style == Style::Realistic) return;

    const auto solid = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < kSide && y < kSide && rgba[At(x, y) + 3] >= 128;
    };
    // An inner stroke about 2 px wide, so the rim stays inside the subject and the shape.
    std::vector<std::uint8_t> stroke(std::size_t(kSide) * kSide);
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            if (!solid(x, y)) continue;
            const auto i = std::size_t(y) * kSide + x;
            for (int dy = -2; dy <= 2 && !stroke[i]; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    if (dx * dx + dy * dy <= 5 && !solid(x + dx, y + dy)) {
                        stroke[i] = 1;
                        break;
                    }
        }
    std::vector<std::uint8_t> result(rgba.size());
    const auto put = [&](std::size_t i, float r, float g, float b, float a) {
        result[i * 4] = static_cast<std::uint8_t>(std::lround(r * 255));
        result[i * 4 + 1] = static_cast<std::uint8_t>(std::lround(g * 255));
        result[i * 4 + 2] = static_cast<std::uint8_t>(std::lround(b * 255));
        result[i * 4 + 3] = static_cast<std::uint8_t>(std::lround(a * 255));
    };
    constexpr float rim = .04F;

    if (Tinted(look.style)) {
        // HUD Tint keeps every detail of the capture as shades of one colour, stretched over the subject's own
        // brightness range and lifted off black, like an image on a Pip-Boy screen. Silhouette is the flat shape.
        detail::Levels levels;
        std::vector<float> lumas;
        for (int y = 0; y < kSide; ++y)
            for (int x = 0; x < kSide; ++x)
                if (solid(x, y)) {
                    const auto* pixel = &rgba[At(x, y)];
                    lumas.push_back(detail::Luma({pixel[0] / 255.0F, pixel[1] / 255.0F, pixel[2] / 255.0F}));
                }
        if (!lumas.empty()) {
            std::sort(lumas.begin(), lumas.end());
            levels = {lumas[lumas.size() / 20], lumas[lumas.size() * 19 / 20]};
        }
        for (int y = 0; y < kSide; ++y)
            for (int x = 0; x < kSide; ++x) {
                if (!solid(x, y)) continue;
                const auto i = std::size_t(y) * kSide + x;
                const auto* pixel = &rgba[At(x, y)];
                const float grey = stroke[i] ? rim : look.style == Style::Silhouette ? 1
                    : .1F + .9F * levels(detail::Luma({pixel[0] / 255.0F, pixel[1] / 255.0F, pixel[2] / 255.0F}));
                put(i, grey, grey, grey, 1);
            }
        std::copy(result.begin(), result.end(), rgba.begin());
        return;
    }

    const auto colour = detail::Smoothed(rgba);
    std::vector<std::uint8_t> ink(colour.size());
    std::vector<float> edges;
    std::vector<float> gradient(colour.size());
    for (int y = 1; y < kSide - 1; ++y)
        for (int x = 1; x < kSide - 1; ++x) {
            const auto i = std::size_t(y) * kSide + x;
            if (!solid(x, y) || stroke[i]) continue;
            const auto luma = [&](int dx, int dy) { return detail::Luma(colour[std::size_t(y + dy) * kSide + x + dx]); };
            const float gx = luma(1, -1) + 2 * luma(1, 0) + luma(1, 1) - luma(-1, -1) - 2 * luma(-1, 0) - luma(-1, 1);
            const float gy = luma(-1, 1) + 2 * luma(0, 1) + luma(1, 1) - luma(-1, -1) - 2 * luma(0, -1) - luma(1, -1);
            gradient[i] = std::hypot(gx, gy);
            edges.push_back(gradient[i]);
        }
    // Feature lines: the strongest few edges (never faint ones), so eyes and rims read even inside one band.
    float threshold = .6F;
    if (!edges.empty()) {
        const auto rank = edges.begin() + static_cast<std::ptrdiff_t>(edges.size() * 94 / 100);
        std::nth_element(edges.begin(), rank, edges.end());
        threshold = std::max(threshold, *rank);
    }
    for (std::size_t i = 0; i < gradient.size(); ++i) ink[i] = gradient[i] > threshold;
    detail::Levels levels;
    {
        std::vector<float> lumas;
        for (int y = 0; y < kSide; ++y)
            for (int x = 0; x < kSide; ++x)
                if (solid(x, y)) lumas.push_back(detail::Luma(colour[std::size_t(y) * kSide + x]));
        if (!lumas.empty()) {
            std::sort(lumas.begin(), lumas.end());
            levels = {lumas[lumas.size() / 20], lumas[lumas.size() * 19 / 20]};
        }
    }
    // Tone bands, cleaned by a majority filter so texture noise does not leave islands, then inked where two
    // bands meet: the contour lines of cel art.
    constexpr int bandCount = 4;
    std::vector<int> band(colour.size(), -1), cleaned;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x)
            if (solid(x, y)) {
                const auto i = std::size_t(y) * kSide + x;
                band[i] = std::min(bandCount - 1, static_cast<int>(levels(detail::Luma(colour[i])) * bandCount));
            }
    for (int pass = 0; pass < 2; ++pass) {
        cleaned = band;
        for (int y = 1; y < kSide - 1; ++y)
            for (int x = 1; x < kSide - 1; ++x) {
                const auto i = std::size_t(y) * kSide + x;
                if (band[i] < 0) continue;
                std::array<int, bandCount> votes{};
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (const int vote = band[std::size_t(y + dy) * kSide + x + dx]; vote >= 0) ++votes[vote];
                const auto winner = static_cast<int>(std::max_element(votes.begin(), votes.end()) - votes.begin());
                if (votes[winner] > votes[band[i]]) cleaned[i] = winner;
            }
        band.swap(cleaned);
    }
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const auto i = std::size_t(y) * kSide + x;
            if (band[i] < 0) continue;
            for (const auto [dx, dy] : {std::pair{1, 0}, std::pair{0, 1}}) {
                if (x + dx >= kSide || y + dy >= kSide) continue;
                const auto j = std::size_t(y + dy) * kSide + x + dx;
                if (band[j] >= 0 && band[j] != band[i]) ink[i] = ink[j] = 1;
            }
        }
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            if (!solid(x, y)) continue;
            const auto i = std::size_t(y) * kSide + x;
            if (stroke[i] || ink[i]) put(i, rim, rim, rim + .01F, 1);
            else {
                const auto banded = detail::Banded(colour[i], band[i]);
                put(i, banded[0], banded[1], banded[2], 1);
            }
        }
    std::copy(result.begin(), result.end(), rgba.begin());
}
}
