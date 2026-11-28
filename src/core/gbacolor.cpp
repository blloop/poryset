#include "core/gbacolor.h"

namespace poryset {

std::optional<GbaColor> GbaColor::fromHex(const QString &text) {
    QString hex = text.trimmed();
    if (hex.startsWith(QLatin1Char('#'))) {
        hex.remove(0, 1);
    }
    if (hex.size() != 6) {
        return std::nullopt;
    }
    bool ok = false;
    const uint value = hex.toUInt(&ok, 16);
    if (!ok) {
        return std::nullopt;
    }
    return fromRgb8((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF);
}

QString GbaColor::toHex() const {
    return QStringLiteral("#%1%2%3")
        .arg(r8(), 2, 16, QLatin1Char('0'))
        .arg(g8(), 2, 16, QLatin1Char('0'))
        .arg(b8(), 2, 16, QLatin1Char('0'))
        .toUpper();
}

ImportedPixel importRgba(QRgb pixel) {
    ImportedPixel result;
    const int alpha = qAlpha(pixel);
    if (alpha == 0) {
        result.color = GbaColor::transparent();
        result.alphaZero = true;
        return result;
    }
    const int r = qRed(pixel), g = qGreen(pixel), b = qBlue(pixel);
    result.color = GbaColor::fromRgb8(r, g, b);
    result.quantized = (r & 7) || (g & 7) || (b & 7);
    result.partialAlpha = alpha < 255;
    return result;
}

} // namespace poryset
