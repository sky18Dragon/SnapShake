// Convert a photo to a test image for the firmware:
//   swift tools/photo_to_pgm.swift <photo> <out.pgm>
// Applies the EXIF orientation, crops to 3:2, scales to 480x720 or 720x480
// and writes 8-bit luma. No metadata is copied.
import CoreGraphics
import Foundation
import ImageIO

func fail(_ message: String) -> Never {
    FileHandle.standardError.write((message + "\n").data(using: .utf8)!)
    exit(1)
}

let args = CommandLine.arguments
guard args.count == 3 else { fail("usage: photo_to_pgm.swift <photo> <out.pgm>") }
let options = [kCGImageSourceCreateThumbnailFromImageAlways: true,
               kCGImageSourceCreateThumbnailWithTransform: true,
               kCGImageSourceThumbnailMaxPixelSize: 1440] as CFDictionary
guard let source = CGImageSourceCreateWithURL(URL(fileURLWithPath: args[1]) as CFURL, nil),
      let image = CGImageSourceCreateThumbnailAtIndex(source, 0, options) else { fail("cannot read \(args[1])") }

let portrait = image.height > image.width
let width = portrait ? 480 : 720, height = portrait ? 720 : 480
let scale = max(CGFloat(width) / CGFloat(image.width), CGFloat(height) / CGFloat(image.height))
let drawn = CGSize(width: CGFloat(image.width) * scale, height: CGFloat(image.height) * scale)
var rgba = [UInt8](repeating: 0, count: width * height * 4)
rgba.withUnsafeMutableBytes { buffer in
    let context = CGContext(data: buffer.baseAddress, width: width, height: height, bitsPerComponent: 8,
                            bytesPerRow: width * 4, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                            bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
    context.interpolationQuality = .high
    context.draw(image, in: CGRect(x: (CGFloat(width) - drawn.width) / 2, y: (CGFloat(height) - drawn.height) / 2,
                                   width: drawn.width, height: drawn.height))
}
var out = "P5\n\(width) \(height)\n255\n".data(using: .ascii)!
for i in stride(from: 0, to: rgba.count, by: 4) {
    out.append(UInt8((299 * Int(rgba[i]) + 587 * Int(rgba[i + 1]) + 114 * Int(rgba[i + 2]) + 500) / 1000))
}
do { try out.write(to: URL(fileURLWithPath: args[2])) } catch { fail("cannot write \(args[2])") }
print("\(image.width)x\(image.height) -> \(width)x\(height)")
