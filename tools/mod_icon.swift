// A freestanding vector emblem for the mod. No fonts, textures or game images.
import CoreGraphics
import Foundation
import ImageIO
import UniformTypeIdentifiers

guard CommandLine.arguments.count == 2 else {
    fatalError("Usage: xcrun swift tools/mod_icon.swift output.jpg")
}
let out = URL(fileURLWithPath: CommandLine.arguments[1])
let space = CGColorSpace(name: CGColorSpace.sRGB)!
let ctx = CGContext(data: nil, width: 1024, height: 1024, bitsPerComponent: 8,
                    bytesPerRow: 0, space: space, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
ctx.translateBy(x: 0, y: 1024)
ctx.scaleBy(x: 1, y: -1)
ctx.setShouldAntialias(true)

func color(_ rgb: Int, _ alpha: CGFloat = 1) -> CGColor {
    let channels = [16, 8, 0].map { CGFloat((rgb >> $0) & 255) / 255 }
    return CGColor(colorSpace: space, components: channels + [alpha])!
}

func gradient(_ palette: [Int], _ start: CGPoint, _ end: CGPoint) {
    let shades = palette.map { color($0) }
    let ramp = CGGradient(colorsSpace: space, colors: shades as CFArray, locations: nil)!
    ctx.drawLinearGradient(ramp, start: start, end: end,
                           options: [.drawsBeforeStartLocation, .drawsAfterEndLocation])
}

func polygon(_ points: [(CGFloat, CGFloat)], _ palette: [Int]) {
    ctx.saveGState()
    ctx.beginPath()
    for (i, pair) in points.enumerated() {
        let p = CGPoint(x: pair.0, y: pair.1)
        if i == 0 { ctx.move(to: p) } else { ctx.addLine(to: p) }
    }
    ctx.closePath()
    let bounds = ctx.boundingBoxOfPath
    ctx.clip()
    gradient(palette, CGPoint(x: bounds.minX, y: bounds.minY), CGPoint(x: bounds.maxX, y: bounds.maxY))
    ctx.restoreGState()
}

gradient([0x203757, 0x111E38, 0x080F20], .zero, CGPoint(x: 850, y: 1060))
let center = CGPoint(x: 512, y: 518)
let glow = CGGradient(colorsSpace: space, colors: [color(0x12ACC2, 0.55), color(0x12375C, 0)] as CFArray,
                      locations: nil)!
ctx.drawRadialGradient(glow, startCenter: center, startRadius: 0, endCenter: center, endRadius: 470, options: [])

// A brass orbit, broken at the four compass points.
for quarter in 0..<4 {
    let a = CGFloat(quarter) * .pi / 2
    ctx.setLineWidth(5)
    ctx.setStrokeColor(color(0xEDD8AC, 0.62))
    ctx.addArc(center: center, radius: 357, startAngle: a + 0.09,
               endAngle: a + .pi / 2 - 0.09, clockwise: false)
    ctx.strokePath()
    ctx.saveGState()
    ctx.translateBy(x: center.x, y: center.y)
    ctx.rotate(by: a)
    polygon([(-12,-357), (0,-386), (12,-357), (0,-330)], [0xFFF0CB, 0xD0A56E])
    ctx.restoreGState()
}

let gold = [0xFFFADE, 0xF8D291, 0xC9894D]
let shadow = [0xA36234, 0x714023]
for mirror in [false, true] {
    ctx.saveGState()
    if mirror { ctx.translateBy(x: 1024, y: 0); ctx.scaleBy(x: -1, y: 1) }
    // Two folded wings form the M. The insets remain visible at small icon sizes.
    polygon([(182,300),(284,315),(478,515),(444,577),(322,452),(322,699),(248,758),(248,381)], shadow)
    polygon([(165,267),(289,288),(481,487),(442,547),(311,416),(311,680),(235,738),(235,356)], gold)
    polygon([(165,267),(289,288),(481,487),(256,326)], [0xFFFCEB,0xFBE1A9])
    polygon([(235,356),(311,416),(311,680),(275,677)], [0xFFEABA,0xDCA45D])
    polygon([(349,526),(447,625),(470,727),(349,640)], [0xFFC575,0xA36031])
    polygon([(349,526),(447,625),(371,601)], [0xFFF7D5,0xE2A868])
    ctx.restoreGState()
}

// Facets of the central crystal.
polygon([(512,226),(605,347),(512,454),(419,347)], [0xE3FFFF,0x31C3D9])
polygon([(512,226),(512,372),(419,347)], [0xFFFFFF,0x65E8F0])
polygon([(512,226),(605,347),(512,372)], [0x4AE5FA,0x068BBE])
polygon([(419,347),(512,372),(512,454)], [0x5DE9F3,0x167AAB])
polygon([(605,347),(512,454),(512,372)], [0x1CBCDE,0x12598D])
polygon([(512,509),(564,590),(512,803),(460,590)], [0xCCFFFF,0x34D9DD,0x1078AD])
polygon([(512,509),(512,803),(460,590)], [0xEDFFFA,0x56F4EB,0x2B9EC5])
polygon([(512,509),(564,590),(512,622),(460,590)], [0xF2FFFF,0x3CE0EB])

guard let image = ctx.makeImage(),
      let writer = CGImageDestinationCreateWithURL(out as CFURL, UTType.jpeg.identifier as CFString, 1, nil) else {
    fatalError("Cannot write mod icon")
}
CGImageDestinationAddImage(writer, image, [kCGImageDestinationLossyCompressionQuality: 0.98] as CFDictionary)
guard CGImageDestinationFinalize(writer) else { fatalError("Failed to finish mod icon") }
