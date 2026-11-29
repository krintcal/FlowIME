#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_TIFF="${1:-$ROOT_DIR/platforms/macos/Resources/menu_icon.tiff}"
mkdir -p "$(dirname "$OUT_TIFF")"

swift - "$OUT_TIFF" <<'SWIFT'
import AppKit
import CoreGraphics
import CoreText

let outPath = CommandLine.arguments[1]

// Render crisp multi-DPI monochrome template representations (16, 32, 64, 128 px)
// so both the 16pt menu bar AND the 64pt Control+Space TextInputSwitcher HUD stay razor-sharp
// and automatically invert (white on dark/blue selection, black on light menu bar) via TISIconIsTemplate=true.
func renderBadgeRep(pixelSize: Int) -> NSBitmapImageRep {
    let rep = NSBitmapImageRep(
        bitmapDataPlanes: nil,
        pixelsWide: pixelSize,
        pixelsHigh: pixelSize,
        bitsPerSample: 8,
        samplesPerPixel: 4,
        hasAlpha: true,
        isPlanar: false,
        colorSpaceName: .deviceRGB,
        bytesPerRow: 0,
        bitsPerPixel: 0
    )!
    rep.size = NSSize(width: 16, height: 16)

    NSGraphicsContext.saveGraphicsState()
    if let gctx = NSGraphicsContext(bitmapImageRep: rep) {
        NSGraphicsContext.current = gctx
        let ctx = gctx.cgContext
        ctx.scaleBy(x: CGFloat(pixelSize) / 16.0, y: CGFloat(pixelSize) / 16.0)
        ctx.setShouldAntialias(true)
        ctx.setAllowsAntialiasing(true)

        // Clean Apple-style rounded square outline + bold 'F' glyph (template alpha mask)
        let box = CGRect(x: 1.0, y: 1.2, width: 14.0, height: 13.6)
        let boxPath = CGPath(roundedRect: box, cornerWidth: 3.2, cornerHeight: 3.2, transform: nil)
        ctx.setStrokeColor(CGColor(gray: 0.0, alpha: 1.0))
        ctx.setLineWidth(1.35)
        ctx.addPath(boxPath)
        ctx.strokePath()

        let font = CTFontCreateWithName("SFProDisplay-Bold" as CFString, 10.2, nil)
        let attrStr = CFAttributedStringCreate(nil, "F" as CFString, [kCTFontAttributeName: font] as CFDictionary)!
        let line = CTLineCreateWithAttributedString(attrStr)
        let runs = CTLineGetGlyphRuns(line) as! [CTRun]
        if let run = runs.first {
            let count = CTRunGetGlyphCount(run)
            var glyphs = [CGGlyph](repeating: 0, count: count)
            var positions = [CGPoint](repeating: .zero, count: count)
            CTRunGetGlyphs(run, CFRangeMake(0, count), &glyphs)
            CTRunGetPositions(run, CFRangeMake(0, count), &positions)

            let glyphGroup = CGMutablePath()
            for i in 0..<count {
                if let gp = CTFontCreatePathForGlyph(font, glyphs[i], nil) {
                    glyphGroup.addPath(gp, transform: CGAffineTransform(translationX: positions[i].x, y: positions[i].y))
                }
            }
            let gBox = glyphGroup.boundingBoxOfPath
            let dx = box.midX - gBox.midX
            let dy = box.midY - gBox.midY
            var t = CGAffineTransform(translationX: dx, y: dy)
            if let centered = glyphGroup.copy(using: &t) {
                ctx.setFillColor(CGColor(gray: 0.0, alpha: 1.0))
                ctx.addPath(centered)
                ctx.fillPath()
            }
        }
    }
    NSGraphicsContext.restoreGraphicsState()
    return rep
}

let img = NSImage(size: NSSize(width: 16, height: 16))
for px in [16, 32, 64, 128] {
    img.addRepresentation(renderBadgeRep(pixelSize: px))
}
guard let tiffData = img.tiffRepresentation(using: .lzw, factor: 0.0) else {
    fputs("Failed to encode multi-DPI TIFF\n", stderr)
    exit(1)
}
try tiffData.write(to: URL(fileURLWithPath: outPath))
SWIFT

echo "✅ Generated multi-DPI template TIFF menu icon: $OUT_TIFF"
