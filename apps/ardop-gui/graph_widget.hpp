// The waterfall / spectrum panel (pnlWaterfall): paints what src/display
// renders, scaled smoothly to whatever size the window gives it, with the
// centre and tuning lines drawn crisp on top.  Clicks, or Enter on a
// keyboard marker, report the panel column (one per display FFT bin).
// Screen readers see it as a graphic.
#pragma once

#include <QImage>
#include <QString>
#include <QWidget>
#include <functional>
#include <optional>
#include <vector>

#include "ardop/display/graphs.hpp"

namespace ardop::gui {

class GraphWidget final : public QWidget {
public:
    explicit GraphWidget(QWidget* parent = nullptr);

    /// The waterfall: kGraphColumns x kWaterfallRows, the latest line at the
    /// top, and each row's tuning lines.
    void showWaterfall(const display::RgbImage& image, std::vector<std::optional<display::GraphLines>> lines);
    /// The spectrum: per column, 0 at the top to 1 at the bottom (empty:
    /// nothing yet), and the latest tuning lines.
    void showSpectrum(std::vector<double> trace, std::optional<display::GraphLines> lines);
    /// Neither: a black panel with this text (upstream's "Graphics Disabled").
    void showText(const QString& text);

    /// Called with the column of a left click, or of the keyboard marker on
    /// Enter or Space: the widget takes focus, Left and Right move the
    /// marker about 12 Hz (two columns; Shift: ten times that), Home puts it
    /// back on the centre, and the marker is drawn while focused.
    void onColumnClicked(std::function<void(int)> handler);
    /// Called when the keyboard marker moves (to name it for screen readers).
    void onMarkerMoved(std::function<void(int)> handler) { moved_ = std::move(handler); }
    [[nodiscard]] int marker() const noexcept { return marker_; }

    /// ARDOP_Win's panel at two screen pixels per bin: 414 x 124.
    [[nodiscard]] QSize sizeHint() const override;
    /// Half that.
    [[nodiscard]] QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    enum class Mode : std::uint8_t { waterfall, spectrum, text };
    Mode mode_ = Mode::text;
    QImage image_;  // the waterfall at its own resolution
    std::vector<std::optional<display::GraphLines>> rowLines_;
    std::vector<double> trace_;
    std::optional<display::GraphLines> lines_;
    QString text_;
    std::function<void(int)> clicked_;
    std::function<void(int)> moved_;
    int marker_ = display::kCentreColumn;

    [[nodiscard]] double columnX(double column) const noexcept;
    void paintLines(class QPainter& p, const display::GraphLines& lines, double top, double bottom) const;
    void moveMarker(int column);
};

}  // namespace ardop::gui
