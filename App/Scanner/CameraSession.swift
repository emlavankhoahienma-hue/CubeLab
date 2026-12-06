import AVFoundation
import UIKit

/// Chụp khung hình, cắt ô vuông giữa, quy về RGB24 và lọc ổn định đa khung.
final class CameraSession: NSObject, AVCaptureVideoDataOutputSampleBufferDelegate {
    let session = AVCaptureSession()
    private let queue = DispatchQueue(label: "cubelab.camera")
    private let output = AVCaptureVideoDataOutput()
    private var device: AVCaptureDevice?
    private var configured = false

    // Trạng thái chỉ truy cập trên `queue`.
    private let engine = CLBVisionEngine()
    private var gridSize = 3
    private var lastSamples: [CLBLabSample] = []
    private var stableCount = 0
    private var armed = false

    static let cropFraction: CGFloat = 0.8
    static let requiredStableFrames = 6
    static let stabilityDeltaE: Float = 3.5

    /// Gọi trên main khi đủ khung ổn định.
    var onStableFace: (([CLBLabSample]) -> Void)?
    /// Tiến độ ổn định 0...1 (main).
    var onProgress: ((Double) -> Void)?
    var onAuthorizationDenied: (() -> Void)?

    func start(gridSize: Int) {
        switch AVCaptureDevice.authorizationStatus(for: .video) {
        case .authorized:
            configureAndRun(gridSize: gridSize)
        case .notDetermined:
            AVCaptureDevice.requestAccess(for: .video) { [weak self] granted in
                guard let self = self else { return }
                if granted {
                    self.configureAndRun(gridSize: gridSize)
                } else {
                    DispatchQueue.main.async { self.onAuthorizationDenied?() }
                }
            }
        default:
            DispatchQueue.main.async { self.onAuthorizationDenied?() }
        }
    }

    private func configureAndRun(gridSize: Int) {
        queue.async { [weak self] in
            guard let self = self else { return }
            self.gridSize = gridSize
            self.stableCount = 0
            self.lastSamples = []
            if !self.configured {
                self.session.beginConfiguration()
                self.session.sessionPreset = .hd1280x720
                if let dev = AVCaptureDevice.default(.builtInWideAngleCamera, for: .video, position: .back),
                   let input = try? AVCaptureDeviceInput(device: dev),
                   self.session.canAddInput(input) {
                    self.session.addInput(input)
                    self.device = dev
                }
                self.output.videoSettings = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA]
                self.output.alwaysDiscardsLateVideoFrames = true
                self.output.setSampleBufferDelegate(self, queue: self.queue)
                if self.session.canAddOutput(self.output) {
                    self.session.addOutput(self.output)
                }
                if let conn = self.output.connection(with: .video), conn.isVideoOrientationSupported {
                    conn.videoOrientation = .portrait
                }
                self.session.commitConfiguration()
                self.configured = true
            }
            if !self.session.isRunning {
                self.session.startRunning()
            }
        }
    }

    func stop() {
        queue.async { [weak self] in
            guard let self = self else { return }
            self.armed = false
            if self.session.isRunning { self.session.stopRunning() }
            self.unlockExposure()
        }
    }

    /// Cho phép bắt khung ổn định cho mặt kế tiếp.
    func arm() {
        queue.async { [weak self] in
            self?.stableCount = 0
            self?.lastSamples = []
            self?.armed = true
        }
    }

    func disarm() {
        queue.async { [weak self] in self?.armed = false }
    }

    func lockExposure() {
        queue.async { [weak self] in
            guard let dev = self?.device else { return }
            do {
                try dev.lockForConfiguration()
                if dev.isExposureModeSupported(.locked) { dev.exposureMode = .locked }
                if dev.isWhiteBalanceModeSupported(.locked) { dev.whiteBalanceMode = .locked }
                dev.unlockForConfiguration()
            } catch {
                // Không khóa được: vẫn quét tiếp với phơi sáng tự động.
            }
        }
    }

    private func unlockExposure() {
        guard let dev = device else { return }
        do {
            try dev.lockForConfiguration()
            if dev.isExposureModeSupported(.continuousAutoExposure) { dev.exposureMode = .continuousAutoExposure }
            if dev.isWhiteBalanceModeSupported(.continuousAutoWhiteBalance) { dev.whiteBalanceMode = .continuousAutoWhiteBalance }
            dev.unlockForConfiguration()
        } catch {
            // Bỏ qua: phiên camera đã dừng.
        }
    }

    // MARK: AVCaptureVideoDataOutputSampleBufferDelegate

    func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer, from connection: AVCaptureConnection) {
        guard armed, let pb = CMSampleBufferGetImageBuffer(sampleBuffer) else { return }
        guard let rgb = Self.croppedRGB(from: pb, fraction: Self.cropFraction, side: 96) else { return }
        let samples = engine.extractFaceLabSamples(
            fromRGBData: rgb, width: 96, height: 96, bytesPerRow: 96 * 3,
            normalizedROI: CGRect(x: 0, y: 0, width: 1, height: 1), gridSize: gridSize)
        guard samples.count == gridSize * gridSize else { return }

        var stable = lastSamples.count == samples.count
        if stable {
            for i in 0..<samples.count where engine.deltaE(from: lastSamples[i], to: samples[i]) > Self.stabilityDeltaE {
                stable = false
                break
            }
        }
        stableCount = stable ? stableCount + 1 : 1
        lastSamples = samples

        let progress = min(1.0, Double(stableCount) / Double(Self.requiredStableFrames))
        DispatchQueue.main.async { [weak self] in self?.onProgress?(progress) }

        if stableCount >= Self.requiredStableFrames {
            armed = false
            DispatchQueue.main.async { [weak self] in self?.onStableFace?(samples) }
        }
    }

    /// Cắt ô vuông giữa (cạnh = fraction * chiều rộng), lấy mẫu gần nhất về side×side RGB24.
    static func croppedRGB(from pb: CVPixelBuffer, fraction: CGFloat, side: Int) -> Data? {
        CVPixelBufferLockBaseAddress(pb, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(pb, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddress(pb) else { return nil }
        let w = CVPixelBufferGetWidth(pb)
        let h = CVPixelBufferGetHeight(pb)
        let stride = CVPixelBufferGetBytesPerRow(pb)
        let crop = Int(CGFloat(min(w, h)) * fraction)
        guard crop >= side else { return nil }
        let x0 = (w - crop) / 2
        let y0 = (h - crop) / 2
        var out = Data(count: side * side * 3)
        out.withUnsafeMutableBytes { (dst: UnsafeMutableRawBufferPointer) in
            let src = base.assumingMemoryBound(to: UInt8.self)
            for y in 0..<side {
                let sy = y0 + y * crop / side
                for x in 0..<side {
                    let sx = x0 + x * crop / side
                    let p = src + sy * stride + sx * 4   // BGRA
                    let o = (y * side + x) * 3
                    dst[o] = p[2]
                    dst[o + 1] = p[1]
                    dst[o + 2] = p[0]
                }
            }
        }
        return out
    }
}
