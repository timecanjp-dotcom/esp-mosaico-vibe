import Foundation
import CoreGraphics
import ImageIO
import UniformTypeIdentifiers
let edge = 480
let context = CGContext(data: nil, width: edge, height: edge, bitsPerComponent: 8,
    bytesPerRow: edge * 4, space: CGColorSpaceCreateDeviceRGB(),
    bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
let colors: [(CGFloat, CGFloat, CGFloat)] = [(1,0,0), (0,1,0), (0,0,1)]
for (index, color) in colors.enumerated() {
    context.setFillColor(CGColor(red: color.0, green: color.1, blue: color.2, alpha: 1))
    context.fill(CGRect(x: index * 160, y: 0, width: 160, height: edge))
}
let image = context.makeImage()!
let output = URL(fileURLWithPath: CommandLine.arguments[1])
let destination = CGImageDestinationCreateWithURL(output as CFURL,
    UTType.jpeg.identifier as CFString, 1, nil)!
CGImageDestinationAddImage(destination, image, [
    kCGImageDestinationLossyCompressionQuality: 0.55,
    kCGImagePropertyJFIFDictionary: [kCGImagePropertyJFIFIsProgressive: false]
] as CFDictionary)
precondition(CGImageDestinationFinalize(destination))
print("Created 480x480 RGB test frame")
