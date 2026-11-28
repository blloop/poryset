#ifndef GBACOLOR_H
#define GBACOLOR_H

#include <QMetaType>
#include <QRgb>
#include <QString>
#include <QtGlobal>

#include <optional>

namespace poryset {

// Rounds an 8-bit channel down to a multiple of 8 (clamped to 0..255 first).
// Example: 67 -> 64, 3 -> 0, 122 -> 120, 255 -> 248.
constexpr int quantizeChannel(int v) {
    return (v < 0 ? 0 : (v > 255 ? 255 : v)) & 0xF8;
}

// A 15-bit GBA color stored in the GBA's BGR555 order:
// bits 0-4 = R, bits 5-9 = G, bits 10-14 = B (bit 15 always 0).
// Every 8-bit channel is a multiple of 8 (channel8 = channel5 << 3); there is
// no way to build a GbaColor that breaks this.
// rgb(248,0,248) is reserved as the transparency color.
class GbaColor {
public:
    // Default-constructed colors are transparent.
    constexpr GbaColor() : m_raw(kTransparentRaw) {}

    static constexpr GbaColor fromRgb5(int r5, int g5, int b5) {
        return GbaColor(static_cast<quint16>(clamp5(r5) | (clamp5(g5) << 5) | (clamp5(b5) << 10)));
    }
    // Clamps to 0..255, then floors each channel to a multiple of 8.
    static constexpr GbaColor fromRgb8(int r, int g, int b) {
        return fromRgb5(quantizeChannel(r) >> 3, quantizeChannel(g) >> 3, quantizeChannel(b) >> 3);
    }
    // Uses the RGB channels of a QRgb and ignores alpha.
    static constexpr GbaColor fromRgb(QRgb rgb) {
        return fromRgb8(qRed(rgb), qGreen(rgb), qBlue(rgb));
    }
    // Bit 15 is ignored.
    static constexpr GbaColor fromRaw(quint16 raw) {
        return GbaColor(static_cast<quint16>(raw & 0x7FFF));
    }
    // Accepts "#RRGGBB" or "RRGGBB"; the result is floored. nullopt if malformed.
    static std::optional<GbaColor> fromHex(const QString &text);

    static constexpr GbaColor transparent() { return GbaColor(kTransparentRaw); }

    constexpr bool isTransparent() const { return m_raw == kTransparentRaw; }

    constexpr int r5() const { return m_raw & 0x1F; }
    constexpr int g5() const { return (m_raw >> 5) & 0x1F; }
    constexpr int b5() const { return (m_raw >> 10) & 0x1F; }
    constexpr int r8() const { return r5() << 3; }
    constexpr int g8() const { return g5() << 3; }
    constexpr int b8() const { return b5() << 3; }
    constexpr quint16 raw() const { return m_raw; }

    // Opaque QRgb. The transparency color comes out as rgb(248,0,248).
    constexpr QRgb toRgb() const { return qRgb(r8(), g8(), b8()); }
    // "#RRGGBB" in upper case.
    QString toHex() const;

    constexpr bool operator==(GbaColor other) const { return m_raw == other.m_raw; }
    constexpr bool operator!=(GbaColor other) const { return m_raw != other.m_raw; }

private:
    static constexpr quint16 kTransparentRaw = 31 | (0 << 5) | (31 << 10); // rgb(248,0,248)

    constexpr explicit GbaColor(quint16 raw) : m_raw(raw) {}
    static constexpr int clamp5(int v) { return v < 0 ? 0 : (v > 31 ? 31 : v); }

    quint16 m_raw;
};

// The result of converting one pixel of an imported PNG.
struct ImportedPixel {
    GbaColor color;
    bool quantized = false;     // an RGB channel was not a multiple of 8 and was floored
    bool alphaZero = false;     // alpha was 0, so the pixel became transparent
    bool partialAlpha = false;  // 0 < alpha < 255; treated as opaque
};

// Import rule: alpha 0 -> transparent; otherwise floor RGB (alpha is ignored).
// rgb(252,0,252) and rgb(255,0,255) floor to rgb(248,0,248), so they become
// transparent on their own.
ImportedPixel importRgba(QRgb pixel);

} // namespace poryset

Q_DECLARE_METATYPE(poryset::GbaColor)

#endif // GBACOLOR_H
