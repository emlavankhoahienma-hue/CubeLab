import AVFoundation
import SwiftUI
import UIKit

final class PreviewUIView: UIView {
    override class var layerClass: AnyClass { AVCaptureVideoPreviewLayer.self }
    var previewLayer: AVCaptureVideoPreviewLayer { layer as! AVCaptureVideoPreviewLayer }

    override func layoutSubviews() {
        super.layoutSubviews()
        // Khung hình dọc 9:16 hiển thị đầy đủ theo chiều rộng, cắt ô vuông giữa.
        let h = bounds.width * 16.0 / 9.0
        previewLayer.frame = CGRect(x: 0, y: (bounds.height - h) / 2, width: bounds.width, height: h)
    }
}

struct CameraPreview: UIViewRepresentable {
    let session: AVCaptureSession

    func makeUIView(context: Context) -> PreviewUIView {
        let v = PreviewUIView()
        v.clipsToBounds = true
        v.backgroundColor = .black
        v.previewLayer.session = session
        v.previewLayer.videoGravity = .resize
        return v
    }

    func updateUIView(_ uiView: PreviewUIView, context: Context) {}
}

/// Khung lưới n×n trùng đúng vùng cắt của bộ xử lý (0.8 cạnh).
struct ScanGridOverlay: View {
    let n: Int
    let progress: Double

    var body: some View {
        GeometryReader { geo in
            let s = min(geo.size.width, geo.size.height) * CameraSession.cropFraction
            let cell = s / CGFloat(n)
            ZStack {
                Rectangle()
                    .stroke(Color.white.opacity(0.9), lineWidth: 1)
                    .frame(width: s, height: s)
                ForEach(1..<n, id: \.self) { i in
                    Path { p in
                        let o = CGFloat(i) * cell
                        p.move(to: CGPoint(x: o, y: 0))
                        p.addLine(to: CGPoint(x: o, y: s))
                        p.move(to: CGPoint(x: 0, y: o))
                        p.addLine(to: CGPoint(x: s, y: o))
                    }
                    .stroke(Color.white.opacity(0.35), lineWidth: 0.5)
                    .frame(width: s, height: s)
                }
            }
            .frame(width: geo.size.width, height: geo.size.height)
            .overlay(alignment: .bottom) {
                Rectangle()
                    .fill(Color.white)
                    .frame(width: geo.size.width * CGFloat(progress), height: 3)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
        }
    }
}
