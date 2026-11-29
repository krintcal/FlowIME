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

// Positive alpha mask template icon: transparent background (alpha=0),
// crisp rounded outline + PingFangSC-Semibold "流" glyph (alpha=1 ONLY on strokes).
// Works flawlessly in menu bar AND Control+Space HUD across light/dark/selected states
// when TISIconIsTemplate=true is declared at Info.plist top-level.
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
        ctx.clear(CGRect(x: 0, y: 0, width: pixelSize, height: pixelSize))
        ctx.scaleBy(x: CGFloat(pixelSize) / 16.0, y: CGFloat(pixelSize) / 16.0)
        ctx.setShouldAntialias(true)
        ctx.setAllowsAntialiasing(true)

        // Subtle rounded frame outline (stroke only, transparent inside!)
        let box = CGRect(x: 1.0, y: 1.2, width: 14.0, height: 13.6)
        let boxPath = CGPath(roundedRect: box, cornerWidth: 3.4, cornerHeight: 3.4, transform: nil)
        ctx.setStrokeColor(CGColor(gray: 0.0, alpha: 1.0))
        ctx.setLineWidth(1.25)
        ctx.addPath(boxPath)
        ctx.strokePath()

        // Centered "流" glyph in PingFangSC-Semibold
        let font = CTFontCreateWithName("PingFangSC-Semibold" as CFString, 9.4, nil)
        let attrStr = CFAttributedStringCreate(nil, "流" as CFString, [kCTFontAttributeName: font] as CFDictionary)!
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

echo "✅ Generated positive-mask multi-DPI template TIFF ('流'): $OUT_TIFF"
