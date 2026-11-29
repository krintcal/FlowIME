#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_PDF="${1:-$ROOT_DIR/platforms/macos/Resources/menu_icon.pdf}"
mkdir -p "$(dirname "$OUT_PDF")"

swift - "$OUT_PDF" <<'SWIFT'
import CoreGraphics
import CoreText
import Foundation

let outPath = CommandLine.arguments[1]
var mediaBox = CGRect(x: 0, y: 0, width: 16, height: 16)
let url = URL(fileURLWithPath: outPath) as CFURL
guard let ctx = CGContext(url, mediaBox: &mediaBox, nil) else {
    fputs("Failed to create PDF context\n", stderr)
    exit(1)
}

// Pure Apple-native boxless vector template PDF (matching macOS 'A' and '拼' in both menu bar
// and Sonoma/Sequoia CursorUIViewService blue inline switcher capsule):
// 100% transparent background, positive alpha ONLY on the centered "流" glyph strokes.
ctx.beginPDFPage(nil)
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
    let dx = 8.0 - gBox.midX
    let dy = 8.0 - gBox.midY
    var t = CGAffineTransform(translationX: dx, y: dy)
    if let centered = glyphGroup.copy(using: &t) {
        ctx.setFillColor(CGColor(gray: 0.0, alpha: 1.0))
        ctx.addPath(centered)
        ctx.fillPath()
    }
}
ctx.endPDFPage()
ctx.closePDF()
SWIFT

echo "✅ Generated boxless vector template PDF ('流'): $OUT_PDF"
