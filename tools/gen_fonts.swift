#!/usr/bin/env swift
// SPDX-License-Identifier: AGPL-3.0-or-later
// gen_fonts.swift — Rasterizes crisp 2-bit AA AvenirNext-DemiBold fonts + 8 physical EL15 keycap icons
import Foundation
import CoreGraphics
import CoreText

struct FontSpec {
    let name: String
    let w: Int
    let h: Int
    let ptSize: CGFloat
    let baselineY: CGFloat
    let fontName: String
    let chars: [String]
    let customGlyphs: [(String, [String])]
}

let ascii95 = (0x20...0x7E).map { String(UnicodeScalar($0)!) }
let extra4  = ["°", "Ω", "µ", "±"]
let full99  = ascii95 + extra4
let lgChars = ["0","1","2","3","4","5","6","7","8","9",".","-"," ","V","A","W","m","Ω","°","C"]

// Pixel-crafted 7x12 physical EL15 keycap icons (indices 99..106 in Sm7x12)
// '#' = alpha 3 (full), '+' = alpha 2, ':' = alpha 1, '.' = 0
let keyIconsSm: [(String, [String])] = [
    ("▲", [
        ".......",
        ".......",
        ".......",
        "...#...",
        "..###..",
        ".#####.",
        "#######",
        ".......",
        ".......",
        ".......",
        ".......",
        ".......",
    ]),
    ("▼", [
        ".......",
        ".......",
        ".......",
        "#######",
        ".#####.",
        "..###..",
        "...#...",
        ".......",
        ".......",
        ".......",
        ".......",
        ".......",
    ]),
    ("◀", [
        ".......",
        ".......",
        "....#..",
        "...##..",
        "..###..",
        ".####..",
        "..###..",
        "...##..",
        "....#..",
        ".......",
        ".......",
        ".......",
    ]),
    ("▶", [
        ".......",
        ".......",
        "..#....",
        "..##...",
        "..###..",
        "..####.",
        "..###..",
        "..##...",
        "..#....",
        ".......",
        ".......",
        ".......",
    ]),
    ("↩", [
        ".......",
        ".......",
        "..#....",
        ".##....",
        "#####+.",
        ".##..##",
        "..#..+#",
        ".....##",
        "..####+",
        ".......",
        ".......",
        ".......",
    ]),
    ("⚙", [
        ".......",
        ".......",
        "...#...",
        ".#.#.#.",
        "..###..",
        "###.###",
        "..###..",
        ".#.#.#.",
        "...#...",
        ".......",
        ".......",
        ".......",
    ]),
    ("⌂", [
        ".......",
        ".......",
        "...#...",
        "..###..",
        ".##+##.",
        "##...##",
        ".#...#.",
        ".#.#.#.",
        ".#####.",
        ".......",
        ".......",
        ".......",
    ]),
    ("⏻", [
        ".......",
        ".......",
        "...#...",
        ".#.#.#.",
        "##.#.##",
        "#..#..#",
        "#.....#",
        "##...##",
        ".#####.",
        ".......",
        ".......",
        ".......",
    ]),
]

// Clean 10x16 left/right arrows for Md10x16 (indices 99..102: ▲ ▼ ◀ ▶)
let keyIconsMd: [(String, [String])] = [
    ("▲", [
        "..........","..........","..........","....##....",
        "...####...","..######..",".########.","..........",
        "..........","..........","..........","..........",
        "..........","..........","..........","..........",
    ]),
    ("▼", [
        "..........","..........","..........",".########.",
        "..######..","...####...","....##....","..........",
        "..........","..........","..........","..........",
        "..........","..........","..........","..........",
    ]),
    ("◀", [
        "..........","..........","..........",".....#....",
        "....##....","...###....","..####....",".#####....",
        "..####....","...###....","....##....",".....#....",
        "..........","..........","..........","..........",
    ]),
    ("▶", [
        "..........","..........","..........","....#.....",
        "....##....","....###...","....####..","....#####.",
        "....####..","....###...","....##....","....#.....",
        "..........","..........","..........","..........",
    ]),
]

let specs = [
    FontSpec(name: "Sm7x12",  w: 7,  h: 12, ptSize: 10.2, baselineY: 2.5, fontName: "AvenirNext-DemiBold", chars: full99,  customGlyphs: keyIconsSm),
    FontSpec(name: "Md10x16", w: 10, h: 16, ptSize: 14.5, baselineY: 3.5, fontName: "AvenirNext-DemiBold", chars: full99,  customGlyphs: keyIconsMd),
    FontSpec(name: "Lg14x24", w: 14, h: 24, ptSize: 22.0, baselineY: 4.5, fontName: "AvenirNext-DemiBold", chars: lgChars, customGlyphs: []),
    FontSpec(name: "Xl18x30", w: 18, h: 30, ptSize: 28.0, baselineY: 5.5, fontName: "AvenirNext-DemiBold", chars: lgChars, customGlyphs: []),
]

func rasterizeGlyph(_ str: String, _ spec: FontSpec) -> [UInt8] {
    let w = spec.w, h = spec.h
    var pixels = [UInt8](repeating: 0, count: w * h)
    let cs = CGColorSpaceCreateDeviceGray()
    guard let ctx = CGContext(data: &pixels, width: w, height: h, bitsPerComponent: 8,
                              bytesPerRow: w, space: cs, bitmapInfo: 0) else { return [] }
    ctx.setFillColor(gray: 0.0, alpha: 1.0)
    ctx.fill(CGRect(x: 0, y: 0, width: w, height: h))
    ctx.setAllowsAntialiasing(true)
    ctx.setShouldAntialias(true)
    ctx.setShouldSmoothFonts(false)

    let font = CTFontCreateWithName(spec.fontName as CFString, spec.ptSize, nil)
    let attrs: [NSAttributedString.Key: Any] = [
        NSAttributedString.Key(kCTFontAttributeName as String): font,
        NSAttributedString.Key(kCTForegroundColorAttributeName as String): CGColor(gray: 1.0, alpha: 1.0),
    ]
    let attrStr = NSAttributedString(string: str, attributes: attrs)
    let line = CTLineCreateWithAttributedString(attrStr)
    let bw = CGFloat(CTLineGetTypographicBounds(line, nil, nil, nil))
    let maxW = CGFloat(w) - 0.6
    if bw > maxW {
        let sx = maxW / bw
        ctx.scaleBy(x: sx, y: 1.0)
        ctx.textPosition = CGPoint(x: 0.3 / sx, y: spec.baselineY)
    } else {
        ctx.textPosition = CGPoint(x: (CGFloat(w) - bw) * 0.5, y: spec.baselineY)
    }
    CTLineDraw(line, ctx)

    let rowBytes = (w + 3) / 4
    var packed = [UInt8](repeating: 0, count: h * rowBytes)
    for y in 0..<h {
        for x in 0..<w {
            let v = Int(pixels[y * w + x])
            let q: UInt8 = v < 42 ? 0 : (v < 110 ? 1 : (v < 185 ? 2 : 3))
            packed[y * rowBytes + (x >> 2)] |= (q << ((x & 3) * 2))
        }
    }
    return packed
}

func packCustom(_ rows: [String], _ w: Int, _ h: Int) -> [UInt8] {
    let rowBytes = (w + 3) / 4
    var packed = [UInt8](repeating: 0, count: h * rowBytes)
    for y in 0..<min(h, rows.count) {
        let chars = Array(rows[y])
        for x in 0..<min(w, chars.count) {
            let q: UInt8
            switch chars[x] {
            case "#": q = 3
            case "+": q = 2
            case ":": q = 1
            default:  q = 0
            }
            packed[y * rowBytes + (x >> 2)] |= (q << ((x & 3) * 2))
        }
    }
    return packed
}

var out = """
// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_fonts.h — Auto-generated 2-bit AA AvenirNext-DemiBold fonts + physical EL15 keycap icons
// Zero-heap Flash tables: Sm7x12 (107), Md10x16 (103), Lg14x24 (20), Xl18x30 (20).
#ifndef EL15_FONTS_H
#define EL15_FONTS_H

#include <stdint.h>

typedef struct {
    uint8_t        u8W;
    uint8_t        u8H;
    uint8_t        u8RowBytes;
    uint8_t        u8Count;
    const uint8_t *pu8Data;
} el15_aafont_t;

"""

var totalBytes = 0
for spec in specs {
    let rowBytes = (spec.w + 3) / 4
    let glyphBytes = spec.h * rowBytes
    let totalCount = spec.chars.count + spec.customGlyphs.count
    totalBytes += totalCount * glyphBytes
    out += "static const uint8_t s_au8Font\(spec.name)[\(totalCount * glyphBytes)] = {\n"
    for (idx, ch) in spec.chars.enumerated() {
        let p = rasterizeGlyph(ch, spec)
        let hex = p.map { String(format: "0x%02X", $0) }.joined(separator: ",")
        let safe = ch == "\\" ? "bslash" : ch
        out += "    \(hex), // [\(idx)] '\(safe)'\n"
    }
    for (cidx, (label, rows)) in spec.customGlyphs.enumerated() {
        let p = packCustom(rows, spec.w, spec.h)
        let hex = p.map { String(format: "0x%02X", $0) }.joined(separator: ",")
        out += "    \(hex), // [\(spec.chars.count + cidx)] '\(label)'\n"
    }
    out += "};\n\n"
    out += "static const el15_aafont_t s_sFont\(spec.name) = { \(spec.w)U, \(spec.h)U, \(rowBytes)U, \(totalCount)U, s_au8Font\(spec.name) };\n\n"
}

out += "#endif // EL15_FONTS_H\n"
try out.write(toFile: "ui/el15_fonts.h", atomically: true, encoding: .utf8)
print("Generated ui/el15_fonts.h (\(totalBytes) bytes total across \(specs.count) AA fonts)")
