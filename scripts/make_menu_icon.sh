#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_TIFF="${1:-$ROOT_DIR/platforms/macos/Resources/menu_icon.tiff}"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT
mkdir -p "$(dirname "$OUT_TIFF")"

# Render 16x16 (@1x) and 32x32 (@2x) boxless positive-alpha PNGs matching Apple SCIM pinyin.tiff,
# then combine with Apple's native `tiffutil -cathidpicheck`!
swift - "$TMP_DIR/icon_1x.png" "$TMP_DIR/icon_2x.png" <<'SWIFT'
import AppKit
import CoreGraphics
import CoreText

func writePNG(pixelSize: Int, path: String) {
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
    ) else { fatalError("CGContext failed") }

    ctx.clear(CGRect(x: 0, y: 0, width: pixelSize, height: pixelSize))
    let scale = CGFloat(pixelSize) / 16.0
    ctx.scaleBy(x: scale, y: scale)
    ctx.setShouldAntialias(true)
    ctx.setAllowsAntialiasing(true)

    let font = CTFontCreateWithName("PingFangSC-Semibold" as CFString, 12.2, nil)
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
        var t = CGAffineTransform(translationX: 8.0 - gBox.midX, y: 8.0 - gBox.midY)
        if let centered = glyphGroup.copy(using: &t) {
            ctx.setFillColor(CGColor(gray: 0.0, alpha: 1.0))
            ctx.addPath(centered)
            ctx.fillPath()
        }
    }

    let cgImg = ctx.makeImage()!
    let rep = NSBitmapImageRep(cgImage: cgImg)
    let data = rep.representation(using: .png, properties: [:])!
    try! data.write(to: URL(fileURLWithPath: path))
}

writePNG(pixelSize: 16, path: CommandLine.arguments[1])
writePNG(pixelSize: 32, path: CommandLine.arguments[2])
SWIFT

tiffutil -cathidpicheck "$TMP_DIR/icon_1x.png" "$TMP_DIR/icon_2x.png" -out "$OUT_TIFF"
echo "✅ Generated Apple SCIM-identical tiffutil HiDPI template icon ('流'): $OUT_TIFF"
