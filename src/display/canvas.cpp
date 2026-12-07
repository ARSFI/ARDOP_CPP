#include "ardop/display/canvas.hpp"

namespace ardop::display {

Colour Canvas::at(int x, int y) const noexcept { return contains(x, y) ? pixels_[index(x, y)] : Colour::none; }

void Canvas::set(int x, int y, Colour colour) noexcept {
    if (contains(x, y)) pixels_[index(x, y)] = colour;
}

Rgb rgb(Colour colour) noexcept {
    switch (colour) {
        case Colour::none: return {0, 0, 0};
        case Colour::black: return {0, 0, 0};
        case Colour::white: return {255, 255, 255};
        case Colour::control: return {240, 240, 240};
        case Colour::tomato: return {255, 99, 71};
        case Colour::chartreuse: return {127, 255, 0};
        case Colour::fuchsia: return {255, 0, 255};
        case Colour::goldenrod: return {218, 165, 32};
        case Colour::orange: return {255, 165, 0};
        case Colour::khaki: return {240, 230, 140};
        case Colour::cyan: return {0, 255, 255};
        case Colour::deepSkyBlue: return {0, 191, 255};
        case Colour::royalBlue: return {65, 105, 225};
        case Colour::navy: return {0, 0, 128};
        case Colour::yellow: return {255, 255, 0};
        case Colour::gold: return {255, 215, 0};
        case Colour::lime: return {0, 255, 0};
        case Colour::powderBlue: return {176, 224, 230};
        case Colour::lightGreen: return {144, 238, 144};
        case Colour::lightSalmon: return {255, 160, 122};
        case Colour::silver: return {192, 192, 192};
        case Colour::skyBlue: return {135, 206, 235};
    }
    return {0, 0, 0};
}

const char* name(Colour colour) noexcept {
    switch (colour) {
        case Colour::none: return "None";
        case Colour::black: return "Black";
        case Colour::white: return "White";
        case Colour::control: return "Control";
        case Colour::tomato: return "Tomato";
        case Colour::chartreuse: return "Chartreuse";
        case Colour::fuchsia: return "Fuchsia";
        case Colour::goldenrod: return "Goldenrod";
        case Colour::orange: return "Orange";
        case Colour::khaki: return "Khaki";
        case Colour::cyan: return "Cyan";
        case Colour::deepSkyBlue: return "DeepSkyBlue";
        case Colour::royalBlue: return "RoyalBlue";
        case Colour::navy: return "Navy";
        case Colour::yellow: return "Yellow";
        case Colour::gold: return "Gold";
        case Colour::lime: return "Lime";
        case Colour::powderBlue: return "PowderBlue";
        case Colour::lightGreen: return "LightGreen";
        case Colour::lightSalmon: return "LightSalmon";
        case Colour::silver: return "Silver";
        case Colour::skyBlue: return "SkyBlue";
    }
    return "?";
}

void Canvas::drawOver(const Canvas& top) noexcept {
    for (int y = 0; y < top.height(); ++y)
        for (int x = 0; x < top.width(); ++x)
            if (const Colour c = top.at(x, y); c != Colour::none) set(x, y, c);
}

}  // namespace ardop::display
