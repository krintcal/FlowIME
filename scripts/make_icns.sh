#!/usr/bin/env bash
set -euo pipefail

SRC_IMG="$1"
OUT_ICNS="$2"

swift - "$SRC_IMG" "$OUT_ICNS" <<'SWIFT'
import AppKit
import Foundation

let args = CommandLine.arguments
guard args.count >= 3,
      let srcImg = NSImage(contentsOfFile: args[1]),
      let cgImg = srcImg.cgImage(forProposedRect: nil, context: nil, hints: nil) else {
    fputs("Failed to load source image\n", stderr)
    exit(1)
}

func renderSquirclePNG(size: Int) -> Data {
    let rep = NSBitmapImageRep(
        bitmapDataPlanes: nil,
        pixelsWide: size,
        pixelsHigh: size,
        bitsPerSample: 8,
        samplesPerPixel: 4,
        hasAlpha: true,
        isPlanar: false,
        colorSpaceName: .deviceRGB,
        bytesPerRow: 0,
        bitsPerPixel: 0
    )!

    NSGraphicsContext.saveGraphicsState()
    let ctx = NSGraphicsContext(bitmapImageRep: rep)!
    NSGraphicsContext.current = ctx
    ctx.imageInterpolation = .high

    NSColor.clear.setFill()
    NSRect(x: 0, y: 0, width: size, height: size).fill()

    let s = CGFloat(size)
    let inset = s * 0.095
    let iconRect = NSRect(x: inset, y: inset, width: s - inset * 2, height: s - inset * 2)
    let radius = iconRect.width * 0.225

    let clipPath = NSBezierPath(roundedRect: iconRect, xRadius: radius, yRadius: radius)
    ctx.cgContext.saveGState()
    clipPath.addClip()

    let w = CGFloat(cgImg.width)
    let h = CGFloat(cgImg.height)
    let cropFrac: CGFloat = 0.145
    let cropRect = CGRect(x: w * cropFrac, y: h * cropFrac, width: w * (1 - 2 * cropFrac), height: h * (1 - 2 * cropFrac))
    if let cropped = cgImg.cropping(to: cropRect) {
        ctx.cgContext.draw(cropped, in: iconRect)
    } else {
        ctx.cgContext.draw(cgImg, in: iconRect)
    }
    ctx.cgContext.restoreGState()
    NSGraphicsContext.restoreGraphicsState()

    return rep.representation(using: .png, properties: [:])!
}

// Standard Apple .icns PNG OSType slots (16px through 1024px Retina)
let slots: [(String, Int)] = [
    ("icp4", 16),
    ("ic11", 32),
    ("icp5", 32),
    ("ic12", 64),
    ("ic07", 128),
    ("ic13", 256),
    ("ic08", 256),
    ("ic14", 512),
    ("ic09", 512),
    ("ic10", 1024),
]

var pngCache: [Int: Data] = [:]
var body = Data()

func appendBE32(_ data: inout Data, _ value: UInt32) {
    var be = value.bigEndian
    withUnsafeBytes(of: &be) { data.append(contentsOf: $0) }
}

for (fourCC, sz) in slots {
    let png = pngCache[sz] ?? {
        let d = renderSquirclePNG(size: sz)
        pngCache[sz] = d
        return d
    }()
    body.append(fourCC.data(using: .ascii)!)
    appendBE32(&body, UInt32(8 + png.count))
    body.append(png)
}

var icns = Data()
icns.append("icns".data(using: .ascii)!)
appendBE32(&icns, UInt32(8 + body.count))
icns.append(body)

try icns.write(to: URL(fileURLWithPath: args[2]))
print("✅ Generated multi-resolution Apple ICNS (\(icns.count) bytes): \(args[2])")
SWIFT
