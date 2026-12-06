import SceneKit
import UIKit
import simd

/// Mô tả một nước xoay theo mã `Move` của lõi C++ (0..53).
struct TurnSpec {
    let axis: simd_float3
    let quarterTurns: Int          // có dấu, theo chiều định nghĩa của nước đi
    let radians: Float             // góc quay SceneKit (đã tính chiều)
    let sign: Float                // phía mặt ngoài trên trục (0 = lớp giữa)
    let predicate: (simd_float3) -> Bool

    init?(code: Int, n: Int) {
        guard code >= 0 && code < 54 else { return nil }
        let base = code / 3
        let amt = code % 3
        let turns = (amt == 0) ? 1 : (amt == 1 ? 2 : -1)
        let t: Float = (n == 3) ? 0.5 : 0.0
        var axis = simd_float3(0, 1, 0)
        var cw: Float = -1
        var sign: Float = 1
        var pred: (simd_float3) -> Bool = { _ in true }
        switch base {
        case 0: axis = [0, 1, 0]; cw = -1; sign = 1;  pred = { $0.y > t }          // U
        case 1: axis = [1, 0, 0]; cw = -1; sign = 1;  pred = { $0.x > t }          // R
        case 2: axis = [0, 0, 1]; cw = -1; sign = 1;  pred = { $0.z > t }          // F
        case 3: axis = [0, 1, 0]; cw = 1;  sign = -1; pred = { $0.y < -t }         // D
        case 4: axis = [1, 0, 0]; cw = 1;  sign = -1; pred = { $0.x < -t }         // L
        case 5: axis = [0, 0, 1]; cw = 1;  sign = -1; pred = { $0.z < -t }         // B
        case 6: axis = [1, 0, 0]; cw = 1;  sign = 0;  pred = { abs($0.x) < 0.5 }   // M
        case 7: axis = [0, 1, 0]; cw = 1;  sign = 0;  pred = { abs($0.y) < 0.5 }   // E
        case 8: axis = [0, 0, 1]; cw = -1; sign = 0;  pred = { abs($0.z) < 0.5 }   // S
        case 9:  axis = [1, 0, 0]; cw = -1; sign = 1;  pred = { $0.x > -0.5 }      // r
        case 10: axis = [1, 0, 0]; cw = 1;  sign = -1; pred = { $0.x < 0.5 }       // l
        case 11: axis = [0, 1, 0]; cw = -1; sign = 1;  pred = { $0.y > -0.5 }      // u
        case 12: axis = [0, 1, 0]; cw = 1;  sign = -1; pred = { $0.y < 0.5 }       // d
        case 13: axis = [0, 0, 1]; cw = -1; sign = 1;  pred = { $0.z > -0.5 }      // f
        case 14: axis = [0, 0, 1]; cw = 1;  sign = -1; pred = { $0.z < 0.5 }       // b
        case 15: axis = [1, 0, 0]; cw = -1; sign = 1                               // x
        case 16: axis = [0, 1, 0]; cw = -1; sign = 1                               // y
        case 17: axis = [0, 0, 1]; cw = -1; sign = 1                               // z
        default: return nil
        }
        self.axis = axis
        self.quarterTurns = turns
        self.radians = cw * Float(turns) * (.pi / 2)
        self.sign = sign
        self.predicate = pred
    }
}

/// Điều khiển cảnh 3D: 27 (hoặc 8) khối đen + sticker phẳng, xoay lớp bằng pivot.
@MainActor
final class CubeSceneController {
    let scene = SCNScene()
    let cameraNode = SCNNode()
    private let cubeRoot = SCNNode()
    private let cubieContainer = SCNNode()
    private let stickerContainer = SCNNode()
    private let pivot = SCNNode()
    private let overlay = SCNNode()
    private var stickerNodes: [SCNNode] = []
    private var stickerCells: [simd_float3] = []
    private var cubieNodes: [SCNNode] = []
    private var cubieCells: [simd_float3] = []
    private var pending: CheckedContinuation<Void, Never>?
    private(set) var n: Int = 3

    static let basePose: simd_quatf = {
        let ry = simd_quatf(angle: -0.62, axis: [0, 1, 0])
        let rx = simd_quatf(angle: 0.5, axis: [1, 0, 0])
        return rx * ry
    }()

    init() {
        scene.background.contents = UIColor.black
        cubeRoot.addChildNode(cubieContainer)
        cubeRoot.addChildNode(stickerContainer)
        cubeRoot.addChildNode(pivot)
        cubeRoot.addChildNode(overlay)
        scene.rootNode.addChildNode(cubeRoot)

        let camera = SCNCamera()
        camera.fieldOfView = 32
        camera.zNear = 0.1
        camera.zFar = 100
        cameraNode.camera = camera
        cameraNode.position = SCNVector3(0, 0, 9.5)
        scene.rootNode.addChildNode(cameraNode)

        let ambient = SCNNode()
        ambient.light = SCNLight()
        ambient.light?.type = .ambient
        ambient.light?.intensity = 1000
        scene.rootNode.addChildNode(ambient)

        build(n: 3)
        resetView(animated: false)
    }

    var view: SCNView?

    // MARK: Dựng cảnh

    func build(n newN: Int) {
        skipAnimation()
        n = newN
        cubieNodes.forEach { $0.removeFromParentNode() }
        stickerNodes.forEach { $0.removeFromParentNode() }
        cubieNodes.removeAll()
        stickerNodes.removeAll()
        cubieCells.removeAll()
        stickerCells.removeAll()

        let off: (Int) -> Float = { Float($0) - Float(newN - 1) / 2 }
        let body = UIColor(white: 0.09, alpha: 1)
        for xi in 0..<newN {
            for yi in 0..<newN {
                for zi in 0..<newN {
                    let box = SCNBox(width: 0.98, height: 0.98, length: 0.98, chamferRadius: 0.06)
                    box.firstMaterial?.diffuse.contents = body
                    box.firstMaterial?.lightingModel = .lambert
                    let node = SCNNode(geometry: box)
                    let cell = simd_float3(off(xi), off(yi), off(zi))
                    node.simdPosition = cell
                    cubieContainer.addChildNode(node)
                    cubieNodes.append(node)
                    cubieCells.append(cell)
                }
            }
        }

        let top = Float(newN - 1) / 2
        for f in 0..<6 {
            for r in 0..<newN {
                for c in 0..<newN {
                    let cell: simd_float3
                    let normal: simd_float3
                    let euler: simd_float3
                    switch f {
                    case 0: cell = [off(c), top, off(r)];   normal = [0, 1, 0];  euler = [-.pi / 2, 0, 0]
                    case 1: cell = [top, -off(r), -off(c)]; normal = [1, 0, 0];  euler = [0, .pi / 2, 0]
                    case 2: cell = [off(c), -off(r), top];  normal = [0, 0, 1];  euler = [0, 0, 0]
                    case 3: cell = [off(c), -top, -off(r)]; normal = [0, -1, 0]; euler = [.pi / 2, 0, 0]
                    case 4: cell = [-top, -off(r), off(c)]; normal = [-1, 0, 0]; euler = [0, -.pi / 2, 0]
                    default: cell = [-off(c), -off(r), -top]; normal = [0, 0, -1]; euler = [0, .pi, 0]
                    }
                    let plane = SCNPlane(width: 0.84, height: 0.84)
                    plane.cornerRadius = 0.09
                    plane.firstMaterial?.diffuse.contents = UIColor.darkGray
                    plane.firstMaterial?.lightingModel = .constant
                    let node = SCNNode(geometry: plane)
                    node.simdPosition = cell + normal * 0.502
                    node.simdEulerAngles = euler
                    node.name = "s\(f * newN * newN + r * newN + c)"
                    stickerContainer.addChildNode(node)
                    stickerNodes.append(node)
                    stickerCells.append(cell)
                }
            }
        }
        cameraNode.position = SCNVector3(0, 0, newN == 3 ? 9.5 : 7.0)
    }

    func setColors(_ colors: [UIColor]) {
        guard colors.count == stickerNodes.count else { return }
        for (i, node) in stickerNodes.enumerated() {
            node.geometry?.firstMaterial?.diffuse.contents = colors[i]
        }
    }

    // MARK: Góc nhìn

    func resetView(animated: Bool) {
        setPose(Self.basePose, animated: animated)
    }

    func setPose(_ q: simd_quatf, animated: Bool) {
        if animated {
            SCNTransaction.begin()
            SCNTransaction.animationDuration = 0.55
            SCNTransaction.animationTimingFunction = CAMediaTimingFunction(name: .easeInEaseOut)
            cubeRoot.simdOrientation = q
            SCNTransaction.commit()
        } else {
            cubeRoot.simdOrientation = q
        }
    }

    /// Đưa mặt `face` (0=U,1=R,2=F,3=D,4=L,5=B) hướng về camera, giữ nhẹ góc nghiêng.
    func focus(face: Int, animated: Bool) {
        let pose: simd_quatf
        switch face {
        case 1: pose = simd_quatf(angle: -.pi / 2, axis: [0, 1, 0])
        case 5: pose = simd_quatf(angle: -.pi, axis: [0, 1, 0])
        case 4: pose = simd_quatf(angle: .pi / 2, axis: [0, 1, 0])
        case 0: pose = simd_quatf(angle: .pi / 2, axis: [1, 0, 0])
        case 3: pose = simd_quatf(angle: -.pi / 2, axis: [1, 0, 0])
        default: pose = simd_quatf(angle: 0, axis: [0, 1, 0])
        }
        setPose(pose, animated: animated)
    }

    func orbit(dx: Float, dy: Float) {
        let ry = simd_quatf(angle: dx * 0.01, axis: [0, 1, 0])
        let rx = simd_quatf(angle: dy * 0.01, axis: [1, 0, 0])
        cubeRoot.simdOrientation = rx * ry * cubeRoot.simdOrientation
    }

    func zoom(scale: Float) {
        let z = min(max(Float(cameraNode.position.z) / scale, 5.0), 16.0)
        cameraNode.position.z = CGFloat(z)
    }

    // MARK: Chạm

    func stickerIndex(at point: CGPoint) -> Int? {
        guard let view = view else { return nil }
        let hits = view.hitTest(point, options: [.searchMode: SCNHitTestSearchMode.closest.rawValue])
        for h in hits {
            if let name = h.node.name, name.hasPrefix("s"), let idx = Int(name.dropFirst()) {
                return idx
            }
        }
        return nil
    }

    // MARK: Hoạt ảnh xoay lớp

    func skipAnimation() {
        pivot.removeAllActions()
        resetPivot()
        if let c = pending {
            pending = nil
            c.resume()
        }
    }

    private func resetPivot() {
        pivot.simdOrientation = simd_quatf(angle: 0, axis: [0, 1, 0])
        for child in pivot.childNodes {
            if child.name != nil {
                stickerContainer.addChildNode(child)
            } else {
                cubieContainer.addChildNode(child)
            }
        }
    }

    func showOverlay(code: Int) {
        hideOverlay()
        guard let spec = TurnSpec(code: code, n: n) else { return }
        var along: [Float] = []
        let axisIdx = spec.axis.x != 0 ? 0 : (spec.axis.y != 0 ? 1 : 2)
        for cell in cubieCells where spec.predicate(cell) {
            along.append(cell[axisIdx])
        }
        guard !along.isEmpty else { return }
        let pos: Float
        if spec.sign > 0 {
            pos = (along.max() ?? 0) + 0.56
        } else if spec.sign < 0 {
            pos = (along.min() ?? 0) - 0.56
        } else {
            pos = along.reduce(0, +) / Float(along.count)
        }

        let ringRadius = CGFloat(n) * 0.62
        let ring = SCNNode(geometry: SCNTorus(ringRadius: ringRadius, pipeRadius: 0.035))
        ring.geometry?.firstMaterial?.diffuse.contents = UIColor.white
        ring.geometry?.firstMaterial?.lightingModel = .constant

        let cone = SCNNode(geometry: SCNCone(topRadius: 0, bottomRadius: 0.13, height: 0.32))
        cone.geometry?.firstMaterial?.diffuse.contents = UIColor.white
        cone.geometry?.firstMaterial?.lightingModel = .constant
        cone.position = SCNVector3(Float(ringRadius), 0, 0)
        // Quay dương quanh +Y đi theo hướng -Z; âm đi theo +Z.
        let positive = spec.radians > 0
        cone.simdEulerAngles = simd_float3(positive ? -.pi / 2 : .pi / 2, 0, 0)

        let holder = SCNNode()
        holder.addChildNode(ring)
        holder.addChildNode(cone)
        if axisIdx == 0 {
            holder.simdEulerAngles = simd_float3(0, 0, .pi / 2)
            holder.simdPosition = simd_float3(pos, 0, 0)
        } else if axisIdx == 1 {
            holder.simdPosition = simd_float3(0, pos, 0)
        } else {
            holder.simdEulerAngles = simd_float3(.pi / 2, 0, 0)
            holder.simdPosition = simd_float3(0, 0, pos)
        }
        overlay.addChildNode(holder)
    }

    func hideOverlay() {
        overlay.childNodes.forEach { $0.removeFromParentNode() }
    }

    func animate(code: Int, duration: TimeInterval) async {
        guard let spec = TurnSpec(code: code, n: n) else { return }
        skipAnimation()
        for (i, node) in stickerNodes.enumerated() where spec.predicate(stickerCells[i]) {
            pivot.addChildNode(node)
        }
        for (i, node) in cubieNodes.enumerated() where spec.predicate(cubieCells[i]) {
            pivot.addChildNode(node)
        }
        let axis = SCNVector3(spec.axis.x, spec.axis.y, spec.axis.z)
        let action = SCNAction.rotate(by: CGFloat(spec.radians), around: axis, duration: max(0.05, duration))
        action.timingMode = .easeInEaseOut
        await withCheckedContinuation { (cont: CheckedContinuation<Void, Never>) in
            pending = cont
            pivot.runAction(action) { [weak self] in
                DispatchQueue.main.async {
                    guard let self = self else { return }
                    if let c = self.pending {
                        self.pending = nil
                        self.resetPivot()
                        c.resume()
                    }
                }
            }
        }
    }
}
