import SceneKit
import SwiftUI
import UIKit

struct CubeSceneView: UIViewRepresentable {
    let controller: CubeSceneController
    let onTapSticker: (Int) -> Void

    func makeCoordinator() -> Coordinator {
        Coordinator(controller: controller, onTap: onTapSticker)
    }

    func makeUIView(context: Context) -> SCNView {
        let view = SCNView(frame: .zero)
        view.scene = controller.scene
        view.pointOfView = controller.cameraNode
        view.backgroundColor = .black
        view.antialiasingMode = .multisampling4X
        view.preferredFramesPerSecond = 120
        view.allowsCameraControl = false
        controller.view = view

        let pan = UIPanGestureRecognizer(target: context.coordinator, action: #selector(Coordinator.handlePan(_:)))
        let pinch = UIPinchGestureRecognizer(target: context.coordinator, action: #selector(Coordinator.handlePinch(_:)))
        let tap = UITapGestureRecognizer(target: context.coordinator, action: #selector(Coordinator.handleTap(_:)))
        view.addGestureRecognizer(pan)
        view.addGestureRecognizer(pinch)
        view.addGestureRecognizer(tap)
        return view
    }

    func updateUIView(_ uiView: SCNView, context: Context) {
        context.coordinator.onTap = onTapSticker
    }

    final class Coordinator: NSObject {
        let controller: CubeSceneController
        var onTap: (Int) -> Void

        init(controller: CubeSceneController, onTap: @escaping (Int) -> Void) {
            self.controller = controller
            self.onTap = onTap
        }

        @objc func handlePan(_ g: UIPanGestureRecognizer) {
            let t = g.translation(in: g.view)
            g.setTranslation(.zero, in: g.view)
            Task { @MainActor in
                controller.orbit(dx: Float(t.x), dy: Float(t.y))
            }
        }

        @objc func handlePinch(_ g: UIPinchGestureRecognizer) {
            let s = Float(g.scale)
            g.scale = 1
            Task { @MainActor in
                controller.zoom(scale: s)
            }
        }

        @objc func handleTap(_ g: UITapGestureRecognizer) {
            let p = g.location(in: g.view)
            Task { @MainActor in
                if let idx = controller.stickerIndex(at: p) {
                    onTap(idx)
                }
            }
        }
    }
}
