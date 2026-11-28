#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_PDF="${1:-$ROOT_DIR/platforms/macos/Resources/menu_icon.pdf}"
mkdir -p "$(dirname "$OUT_PDF")"

swift - "$OUT_PDF" <<'SWIFT'
import AppKit
import CoreGraphics
import CoreText

let outPath = CommandLine.arguments[1]
var mediaBox = CGRect(x: 0, y: 0, width: 16, height: 16)
let url = URL(fileURLWithPath: outPath) as CFURL
guard let ctx = CGContext(url, mediaBox: &mediaBox, nil) else {
    fputs("Failed to create PDF context\n", stderr)
    exit(1)
}

ctx.beginPDFPage(nil)
// Apple-native 16x16pt template menu bar badge proportions (matching [拼] / [A] / [S])
let pillRect = CGRect(x: 0.5, y: 1.7, width: 15.0, height: 12.6)
let pillPath = CGPath(roundedRect: pillRect, cornerWidth: 3.0, cornerHeight: 3.0, transform: nil)

let font = CTFontCreateWithName("PingFangSC-Semibold" as CFString, 9.2, nil)
let attrStr = CFAttributedStringCreate(nil, "清" as CFString, [kCTFontAttributeName: font] as CFDictionary)!
let line = CTLineCreateWithAttributedString(attrStr)
let runs = CTLineGetGlyphRuns(line) as! [CTRun]

let combined = CGMutablePath()
combined.addPath(pillPath)

if let run = runs.first {
    let count = CTRunGetGlyphCount(run)
    var glyphs = [CGGlyph](repeating: 0, count: count)
    var positions = [CGPoint](repeating: .zero, count: count)
    CTRunGetGlyphs(run, CFRangeMake(0, count), &glyphs)
    CTRunGetPositions(run, CFRangeMake(0, count), &positions)

    let glyphGroup = CGMutablePath()
    for i in 0..<count {
        if let gp = CTFontCreatePathForGlyph(font, glyphs[i], nil) {
            let t = CGAffineTransform(translationX: positions[i].x, y: positions[i].y)
            glyphGroup.addPath(gp, transform: t)
        }
    }
    let gBox = glyphGroup.boundingBoxOfPath
    let dx = pillRect.midX - gBox.midX
    let dy = pillRect.midY - gBox.midY
    let centerT = CGAffineTransform(translationX: dx, y: dy)
    combined.addPath(glyphGroup, transform: centerT)
}

ctx.setFillColor(CGColor(gray: 0.0, alpha: 1.0))
ctx.addPath(combined)
ctx.fillPath(using: .evenOdd)
ctx.endPDFPage()
ctx.closePDF()
SWIFT

echo "✅ Generated 16x16pt template PDF menu icon: $OUT_PDF"
