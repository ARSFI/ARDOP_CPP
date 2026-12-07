// Colours and pixel canvases for the GUI's graphics (ARDOP_Win 1.0.2.9
// Main.vb).  Upstream draws System.Drawing bitmaps pixel by pixel with
// named .NET colours; the port renders the same pixels into a Canvas of
// those names, and the GUI only paints it.  Qt-free, so the rendering is
// tested without a display.
#pragma once

#include <cstdint>
#include <vector>

namespace ardop::display {

/// The .NET named colours upstream's main window uses.  `none` is an unset
/// pixel of a new Bitmap (transparent: what was drawn before shows through,
/// which on a cleared panel is black).  `control` is SystemColors.Control,
/// the default label background.
enum class Colour : std::uint8_t {
    none,
    black,
    white,
    control,
    tomato,
    chartreuse,
    fuchsia,
    goldenrod,
    orange,
    khaki,
    cyan,
    deepSkyBlue,
    royalBlue,
    navy,
    yellow,
    gold,
    lime,
    powderBlue,
    lightGreen,
    lightSalmon,
    silver,
    skyBlue,
};

struct Rgb {
    std::uint8_t r, g, b;
    bool operator==(const Rgb&) const = default;
};

/// The colour's sRGB value (.NET's KnownColor table; `control` is the
/// Windows default 240,240,240 and `none` is black, the cleared panel).
[[nodiscard]] Rgb rgb(Colour colour) noexcept;
/// The .NET name ("DeepSkyBlue", "Control"), for tests and logs.
[[nodiscard]] const char* name(Colour colour) noexcept;

/// A width × height grid of colours, all `none` to start.
class Canvas {
public:
    Canvas() = default;
    Canvas(int width, int height) : width_(width), height_(height), pixels_(static_cast<std::size_t>(width * height)) {}

    [[nodiscard]] int width() const noexcept { return width_; }
    [[nodiscard]] int height() const noexcept { return height_; }
    [[nodiscard]] bool contains(int x, int y) const noexcept { return x >= 0 && y >= 0 && x < width_ && y < height_; }

    /// The pixel at (x, y), or `none` outside the canvas.
    [[nodiscard]] Colour at(int x, int y) const noexcept { return contains(x, y) ? pixels_[index(x, y)] : Colour::none; }
    /// Bitmap.SetPixel; outside the canvas it does nothing (upstream throws,
    /// and every caller catches or cannot reach the edge).
    void set(int x, int y, Colour colour) noexcept {
        if (contains(x, y)) pixels_[index(x, y)] = colour;
    }
    void fill(Colour colour) noexcept {
        for (auto& p : pixels_) p = colour;
    }
    /// Graphics.DrawImage of `top` at (0, 0): its unset pixels leave these.
    void drawOver(const Canvas& top) noexcept;

    bool operator==(const Canvas&) const = default;

private:
    [[nodiscard]] std::size_t index(int x, int y) const noexcept {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x);
    }
    int width_ = 0, height_ = 0;
    std::vector<Colour> pixels_;
};

}  // namespace ardop::display
