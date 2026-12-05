import AppKit
import CoreGraphics
import ImageIO
import UniformTypeIdentifiers

struct Scene: Decodable { let objects: [Shape] }
struct Shape: Decodable {
    let parent, x, y, w, h: Int
    let name: String?
    let bg_color, border_color: String?
    let radius, border_width: Int?
}

let root = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
let layout = root.appending(path: "projects/mosaico_shell/components/app_shell/ui/main.json")
let shapes = try JSONDecoder().decode(Scene.self, from: Data(contentsOf: layout)).objects
let ios = root.appending(path: "development/iphone-screen/ios/MosaicoScreen/Assets.xcassets")
let android = root.appending(path: "development/android-mosaico/app/src/main/res/drawable-nodpi")
try FileManager.default.createDirectory(at: android, withIntermediateDirectories: true)

func color(_ html: String) -> CGColor {
    let n = UInt32(html.dropFirst(), radix: 16)!
    return CGColor(red: CGFloat((n >> 16) & 255) / 255, green: CGFloat((n >> 8) & 255) / 255,
                   blue: CGFloat(n & 255) / 255, alpha: 1)
}

func draw(_ shape: Shape, at origin: CGPoint, in context: CGContext) {
    let rect = CGRect(x: origin.x + CGFloat(shape.x), y: origin.y + CGFloat(shape.y),
                      width: CGFloat(shape.w), height: CGFloat(shape.h))
    let radius = CGFloat(shape.radius ?? 0)
    if let fill = shape.bg_color {
        context.addPath(CGPath(roundedRect: rect, cornerWidth: radius, cornerHeight: radius, transform: nil))
        context.setFillColor(color(fill))
        context.fillPath()
    }
    if let border = shape.border_color, let width = shape.border_width {
        let inset = CGFloat(width) / 2
        context.addPath(CGPath(roundedRect: rect.insetBy(dx: inset, dy: inset),
                               cornerWidth: max(0, radius - inset), cornerHeight: max(0, radius - inset), transform: nil))
        context.setStrokeColor(color(border))
        context.setLineWidth(CGFloat(width))
        context.strokePath()
    }
}

for module in ["mirror", "recorder", "camera", "radio"] {
    let index = shapes.firstIndex { $0.name == "icon0_\(module)" }!
    let group = shapes[index]
    let tile = shapes.first { $0.name == "open_mirror" }!
    let pixels = 144
    let context = CGContext(data: nil, width: pixels, height: pixels, bitsPerComponent: 8, bytesPerRow: 0,
                            space: CGColorSpace(name: CGColorSpace.sRGB)!,
                            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    context.translateBy(x: 0, y: CGFloat(pixels))
    context.scaleBy(x: CGFloat(pixels) / CGFloat(tile.w), y: -CGFloat(pixels) / CGFloat(tile.h))
    draw(tile, at: .zero, in: context)
    let origin = CGPoint(x: group.x, y: group.y)
    for child in shapes where child.parent == index { draw(child, at: origin, in: context) }
    let png = "module_\(module).png"
    let imageset = ios.appending(path: "module_\(module).imageset")
    try FileManager.default.createDirectory(at: imageset, withIntermediateDirectories: true)
    for url in [imageset.appending(path: png), android.appending(path: png)] {
        let destination = CGImageDestinationCreateWithURL(url as CFURL, UTType.png.identifier as CFString, 1, nil)!
        CGImageDestinationAddImage(destination, context.makeImage()!, nil)
        precondition(CGImageDestinationFinalize(destination))
    }
    let contents = """
    {
      "images": [{ "filename": "\(png)", "idiom": "universal", "scale": "3x" }],
      "info": { "author": "xcode", "version": 1 }
    }
    """
    try contents.write(to: imageset.appending(path: "Contents.json"), atomically: true, encoding: .utf8)
}
