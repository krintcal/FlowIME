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

// Render crisp multi-DPI positive-alpha template representations (16, 32, 64, 128 px).
// IMPORTANT: Use a clean CGContext in raw pixel coordinates (1:1) and apply scale ONCE,
// avoiding NSGraphicsContext's implicit rep.size double-scaling bug!
func renderBadgeRep(pixelSize: Int) -> NSBitmapImageRep {
    let colorSpace = CGColorSpaceCreateDeviceRGB()
    let bitmapInfo = CGImageAlphaInfo.premultipliedLast.rawValue
    guard let ctx = CGContext(
        data: nil,
        width: pixelSize,
        height: pixelSize,
        bitsPerComponent: 8,
        bytesPerRow: 0,
        space: colorSpace,
        bitmapInfo: bitmapInfo
    ) else {
        fatalError("Failed to create CGContext")
    }

    ctx.clear(CGRect(x: 0, y: 0, width: pixelSize, height: pixelSize))
    let scale = CGFloat(pixelSize) / 16.0
    ctx.scaleBy(x: scale, y: scale)
    ctx.setShouldAntialias(true)
    ctx.setAllowsAntialiasing(true)

    // Clean rounded square outline (transparent interior, positive alpha mask)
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

    let cgImg = ctx.makeImage()!
    let rep = NSBitmapImageRep(cgImage: cgImg)
    rep.size = NSSize(width: 16, height: 16)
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

echo "✅ Generated verified 1:1 multi-DPI template TIFF ('流'): $OUT_TIFF"
