import SwiftUI
import UIKit

enum CubeKind: String, CaseIterable, Identifiable {
    case cube3 = "3×3"
    case cube2 = "2×2"
    var id: String { rawValue }
    var n: Int { self == .cube3 ? 3 : 2 }
    var stickerCount: Int { n * n * 6 }
}

enum PanelTab: String, CaseIterable, Identifiable {
    case scan = "Quét"
    case paint = "Tô màu"
    case solve = "Giải"
    var id: String { rawValue }
}

struct Choice: Identifiable, Hashable {
    let id: Int
    let title: String
}

enum SolveCatalog {
    static let methods3: [Choice] = [
        Choice(id: 0, title: "Kociemba (tối ưu)"),
        Choice(id: 1, title: "CFOP"),
        Choice(id: 2, title: "Roux")
    ]
    static let methods2: [Choice] = [
        Choice(id: 3, title: "Tối ưu 2×2"),
        Choice(id: 4, title: "Ortega (PBL)"),
        Choice(id: 5, title: "CLL")
    ]
    static let cross: [Choice] = [
        Choice(id: 0, title: "Cross"), Choice(id: 1, title: "X-Cross"),
        Choice(id: 2, title: "XX-Cross"), Choice(id: 3, title: "XXX-Cross")
    ]
    static let f2l: [Choice] = [
        Choice(id: 0, title: "F2L chuẩn"), Choice(id: 1, title: "Keyhole"),
        Choice(id: 2, title: "Multislotting"), Choice(id: 3, title: "Pseudo-slotting"),
        Choice(id: 4, title: "Edge Control")
    ]
    static let lastSlot: [Choice] = [
        Choice(id: 0, title: "Tự động"), Choice(id: 1, title: "WV"), Choice(id: 2, title: "SV"),
        Choice(id: 3, title: "VLS"), Choice(id: 4, title: "OLS"), Choice(id: 5, title: "VHLS"),
        Choice(id: 6, title: "ZBLS"), Choice(id: 7, title: "CLS")
    ]
    static let lastLayer: [Choice] = [
        Choice(id: 0, title: "OLL + PLL"), Choice(id: 1, title: "2-Look OLL + PLL"),
        Choice(id: 2, title: "COLL + EPLL"), Choice(id: 3, title: "OLLCP + EPLL"),
        Choice(id: 4, title: "ZBLL"), Choice(id: 5, title: "1LLL"),
        Choice(id: 6, title: "2GLL"), Choice(id: 7, title: "ELL")
    ]
    static let neutrality: [Choice] = [
        Choice(id: 0, title: "Cố định đáy"), Choice(id: 1, title: "Trắng/Vàng"), Choice(id: 2, title: "Đủ 6 màu")
    ]
}

struct SolveSettings {
    var method = 1
    var cross = 0
    var f2l = 0
    var lastSlot = 0
    var lastLayer = 0
    var neutrality = 2
}

struct FlatMove: Identifiable {
    let id: Int
    let code: Int
    let name: String
    let stage: Int
}

@MainActor
final class AppModel: ObservableObject {
    let scene = CubeSceneController()
    let engine: CLBSolverEngine
    let vision = CLBVisionEngine()
    let camera = CameraSession()
    let hasDatabase: Bool

    @Published var kind: CubeKind = .cube3
    @Published var tab: PanelTab = .scan
    @Published var stickers: [Int]
    @Published var paintColor: Int = 0
    @Published var settings = SolveSettings()

    // Quét
    static let scanOrder: [Int] = [2, 1, 5, 4, 0, 3]   // F, R, B, L, U, D
    @Published var scanStep = 0
    @Published var isScanning = false
    @Published var scanProgress: Double = 0
    @Published var scanMessage: String?
    @Published var scanLabs: [[CLBLabSample]?] = Array(repeating: nil, count: 6)
    @Published var scanClassified = false

    // Giải
    @Published var isSolving = false
    @Published var result: CLBSolveResult?
    @Published var solveError: String?
    @Published var moveIndex = 0
    @Published var isPlaying = false
    @Published var speed: Double = 1.0
    @Published var flatMoves: [FlatMove] = []
    @Published var stageStarts: [Int] = []
    private var states: [[Int]] = []
    private var cancelToken: CLBCancelToken?
    private var playTask: Task<Void, Never>?

    init() {
        let path = Bundle.main.path(forResource: "algs", ofType: "bin")
        hasDatabase = path != nil
        engine = CLBSolverEngine(databasePath: path)
        stickers = AppModel.solvedStickers(n: 3)
        scene.setColors(colors(for: stickers))
        camera.onStableFace = { [weak self] samples in
            Task { @MainActor in self?.didCaptureFace(samples) }
        }
        camera.onProgress = { [weak self] p in
            Task { @MainActor in self?.scanProgress = p }
        }
        camera.onAuthorizationDenied = { [weak self] in
            Task { @MainActor in
                self?.isScanning = false
                self?.scanMessage = "Chưa cấp quyền camera. Bật trong Cài đặt > CubeLab > Camera."
            }
        }
        let eng = engine
        Task.detached(priority: .utility) { eng.warmUp() }
    }

    static func solvedStickers(n: Int) -> [Int] {
        (0..<(n * n * 6)).map { $0 / (n * n) }
    }

    var n: Int { kind.n }

    // MARK: Màu hiển thị

    func colors(for ids: [Int]) -> [UIColor] {
        ids.map { ($0 >= 0 && $0 < 6) ? Theme.stickerUIColors[$0] : Theme.unknownSticker }
    }

    func refreshScene() {
        if tab == .scan && !scanClassified {
            scene.setColors(liveScanColors())
        } else {
            scene.setColors(colors(for: currentDisplayStickers))
        }
    }

    var currentDisplayStickers: [Int] {
        (tab == .solve && !states.isEmpty) ? states[min(moveIndex, states.count - 1)] : stickers
    }

    private func liveScanColors() -> [UIColor] {
        var out = Array(repeating: Theme.unknownSticker, count: kind.stickerCount)
        let cells = n * n
        for f in 0..<6 {
            guard let labs = scanLabs[f], labs.count == cells else { continue }
            for i in 0..<cells {
                out[f * cells + i] = uiColor(lab: labs[i].l, a: labs[i].a, b: labs[i].b)
            }
        }
        return out
    }

    // MARK: Chung

    func setKind(_ newKind: CubeKind) {
        guard newKind != kind else { return }
        stopEverything()
        kind = newKind
        stickers = AppModel.solvedStickers(n: newKind.n)
        settings.method = (newKind == .cube3) ? 1 : 4
        scene.build(n: newKind.n)
        resetScan()
        clearSolution()
        refreshScene()
    }

    func selectTab(_ t: PanelTab) {
        guard t != tab else { return }
        if tab == .scan { stopScanning() }
        tab = t
        scene.hideOverlay()
        if t == .scan { focusCurrentScanFace(animated: true) } else { scene.resetView(animated: true) }
        refreshScene()
    }

    func stopEverything() {
        stopScanning()
        cancelSolve()
        stopPlayback()
    }

    var validationMessage: String? {
        engine.validateStickers(stickers.map { NSNumber(value: $0) }, is2x2: kind == .cube2)
    }

    // MARK: Chạm sticker

    func tapSticker(_ idx: Int) {
        let cells = n * n
        switch tab {
        case .paint:
            if kind == .cube3 && idx % cells == cells / 2 { return }   // giữ tâm làm mốc màu
            guard idx >= 0 && idx < stickers.count else { return }
            stickers[idx] = paintColor
            clearSolution()
            Haptics.select()
            refreshScene()
        case .scan:
            let face = idx / cells
            if scanClassified {
                stickers = engine.rotateFaceOnly(at: face, turnsCW: 1,
                                                 toStickers: stickers.map { NSNumber(value: $0) },
                                                 is2x2: kind == .cube2).map { $0.intValue }
                Haptics.tap()
                refreshScene()
            } else if let labs = scanLabs[face], labs.count == cells {
                var rotated = labs
                for r in 0..<n {
                    for c in 0..<n {
                        rotated[r * n + c] = labs[(n - 1 - c) * n + r]
                    }
                }
                scanLabs[face] = rotated
                Haptics.tap()
                refreshScene()
            }
        case .solve:
            break
        }
    }

    func resetCube() {
        stopEverything()
        stickers = AppModel.solvedStickers(n: n)
        clearSolution()
        resetScan()
        refreshScene()
    }

    func scramble() {
        stopEverything()
        let seed = UInt64.random(in: 1...UInt64.max)
        let s = engine.generateScramble2x2(kind == .cube2, seed: seed)
        stickers = s.stickers.map { $0.intValue }
        clearSolution()
        resetScan()
        scanClassified = true
        Haptics.tap()
        refreshScene()
    }

    // MARK: Quét

    static let faceHints: [Int: String] = [
        2: "Mặt trước: để mặt trên của khối hướng lên.",
        1: "Xoay cả khối sang trái để mặt bên phải ra trước.",
        5: "Xoay tiếp sang trái: mặt sau ra trước.",
        4: "Xoay tiếp sang trái: mặt bên trái ra trước.",
        0: "Lật mặt trên ra trước (cạnh sau của khối ở phía trên khung).",
        3: "Lật mặt dưới ra trước (cạnh trước của khối ở phía trên khung)."
    ]

    var currentScanFace: Int { AppModel.scanOrder[min(scanStep, 5)] }

    var scanInstruction: String {
        if scanClassified { return "Đã quét đủ 6 mặt. Chạm mặt trên khối 3D để xoay 90°." }
        let face = currentScanFace
        return "Mặt \(scanStep + 1)/6 (\(Theme.faceLetters[face])). " + (AppModel.faceHints[face] ?? "")
    }

    func resetScan() {
        stopScanning()
        scanStep = 0
        scanLabs = Array(repeating: nil, count: 6)
        scanClassified = false
        scanMessage = nil
        scanProgress = 0
    }

    func startScanning() {
        if scanClassified { resetScan() }
        scanMessage = nil
        isScanning = true
        focusCurrentScanFace(animated: true)
        camera.start(gridSize: n)
        camera.arm()
    }

    func stopScanning() {
        guard isScanning else { return }
        isScanning = false
        camera.stop()
        scanProgress = 0
    }

    func focusCurrentScanFace(animated: Bool) {
        if tab == .scan && !scanClassified {
            scene.focus(face: currentScanFace, animated: animated)
        }
    }

    func rescanFace(step: Int) {
        guard step >= 0 && step < 6 else { return }
        scanClassified = false
        let face = AppModel.scanOrder[step]
        scanLabs[face] = nil
        scanStep = step
        scanMessage = nil
        if !isScanning { startScanning() } else { camera.arm() }
        focusCurrentScanFace(animated: true)
        refreshScene()
    }

    private func didCaptureFace(_ samples: [CLBLabSample]) {
        guard isScanning else { return }
        let face = currentScanFace
        scanLabs[face] = samples
        Haptics.success()
        if scanStep == 0 { camera.lockExposure() }

        // Bước kế tiếp: mặt đầu tiên còn thiếu.
        if let next = AppModel.scanOrder.firstIndex(where: { scanLabs[$0] == nil }) {
            scanStep = next
            camera.arm()
            focusCurrentScanFace(animated: true)
            refreshScene()
        } else {
            finishScan()
        }
    }

    private func finishScan() {
        stopScanning()
        var all: [CLBLabSample] = []
        for f in 0..<6 { all.append(contentsOf: scanLabs[f] ?? []) }
        let rec = (kind == .cube3) ? vision.classifyAndRecover3x3(all) : vision.classifyAndRecover2x2(all)
        if rec.recovered {
            stickers = rec.stickers.map { $0.intValue }
            scanClassified = true
            scanMessage = rec.summaryVi.isEmpty ? nil : rec.summaryVi
            clearSolution()
            scene.resetView(animated: true)
        } else {
            scanMessage = rec.diagnosticVi.isEmpty ? "Không nhận diện được khối. Hãy quét lại mặt nghi ngờ." : rec.diagnosticVi
            Haptics.failure()
        }
        refreshScene()
    }

    // MARK: Giải

    func clearSolution() {
        stopPlayback()
        result = nil
        solveError = nil
        states = []
        flatMoves = []
        stageStarts = []
        moveIndex = 0
        scene.hideOverlay()
    }

    private func makeOptions() -> CLBSolveOptions {
        let o = CLBSolveOptions()
        o.mode = CLBSolveMode(rawValue: settings.method) ?? .CFOP
        o.cross = CLBCrossOption(rawValue: settings.cross) ?? .standard
        o.f2l = CLBF2LOption(rawValue: settings.f2l) ?? .standard
        o.lastSlot = CLBLastSlotOption(rawValue: settings.lastSlot) ?? .auto
        o.lastLayer = CLBLastLayerOption(rawValue: settings.lastLayer) ?? .OLLPLL
        o.colorNeutrality = CLBColorNeutrality(rawValue: settings.neutrality) ?? .sixColor
        o.timeBudgetMs = 400
        return o
    }

    func solve() {
        cancelSolve()
        clearSolution()
        if let msg = validationMessage {
            solveError = msg
            Haptics.failure()
            return
        }
        let token = CLBCancelToken()
        cancelToken = token
        isSolving = true
        let nums = stickers.map { NSNumber(value: $0) }
        let opts = makeOptions()
        let eng = engine
        let is2 = kind == .cube2
        Task.detached(priority: .userInitiated) { [weak self] in
            let res = is2
                ? eng.solve2x2(withStickers: nums, options: opts, cancelToken: token)
                : eng.solve3x3(withStickers: nums, options: opts, cancelToken: token)
            await self?.finishSolve(res, token: token)
        }
    }

    func cancelSolve() {
        cancelToken?.cancel()
        cancelToken = nil
        isSolving = false
    }

    private func finishSolve(_ res: CLBSolveResult, token: CLBCancelToken) {
        guard cancelToken === token else { return }
        cancelToken = nil
        isSolving = false
        if res.cancelled { return }
        guard res.success && res.verified else {
            solveError = res.errorVi.isEmpty ? "Không tìm được lời giải." : res.errorVi
            Haptics.failure()
            return
        }
        result = res
        var flat: [FlatMove] = []
        var starts: [Int] = []
        for (si, stage) in res.stages.enumerated() {
            starts.append(flat.count)
            for (k, code) in stage.moveCodes.enumerated() {
                flat.append(FlatMove(id: flat.count, code: code.intValue, name: stage.moveNames[k], stage: si))
            }
        }
        flatMoves = flat
        stageStarts = starts
        var st: [[Int]] = [stickers]
        var cur = stickers.map { NSNumber(value: $0) }
        for m in flat {
            cur = engine.applyMoveCode(m.code, toStickers: cur, is2x2: kind == .cube2)
            st.append(cur.map { $0.intValue })
        }
        states = st
        moveIndex = 0
        Haptics.success()
        refreshScene()
    }

    // MARK: Phát lời giải

    private func inverseCode(_ code: Int) -> Int {
        let base = code / 3
        let amt = code % 3
        return base * 3 + (amt == 0 ? 2 : (amt == 2 ? 0 : 1))
    }

    func stopPlayback() {
        playTask?.cancel()
        playTask = nil
        isPlaying = false
        scene.skipAnimation()
    }

    func jump(to index: Int) {
        guard !states.isEmpty else { return }
        stopPlayback()
        moveIndex = max(0, min(index, flatMoves.count))
        Haptics.select()
        updateOverlayForNext()
        refreshScene()
    }

    private func updateOverlayForNext() {
        if moveIndex < flatMoves.count {
            scene.showOverlay(code: flatMoves[moveIndex].code)
        } else {
            scene.hideOverlay()
        }
    }

    func stepForward() async {
        guard moveIndex < flatMoves.count else { return }
        let m = flatMoves[moveIndex]
        scene.hideOverlay()
        await scene.animate(code: m.code, duration: 0.45 / max(0.25, speed))
        if Task.isCancelled { return }
        moveIndex += 1
        Haptics.tap()
        refreshScene()
        updateOverlayForNext()
    }

    func stepBackward() async {
        guard moveIndex > 0 else { return }
        let m = flatMoves[moveIndex - 1]
        scene.hideOverlay()
        // Hoạt ảnh nước ngược trên trạng thái hiện tại, rồi đặt về trạng thái đã tính sẵn.
        await scene.animate(code: inverseCode(m.code), duration: 0.45 / max(0.25, speed))
        if Task.isCancelled { return }
        moveIndex -= 1
        Haptics.tap()
        refreshScene()
        updateOverlayForNext()
    }

    func manualStep(forward: Bool) {
        guard !flatMoves.isEmpty else { return }
        stopPlayback()
        playTask = Task { [weak self] in
            guard let self = self else { return }
            if forward { await self.stepForward() } else { await self.stepBackward() }
        }
    }

    func togglePlay() {
        if isPlaying {
            stopPlayback()
            updateOverlayForNext()
            return
        }
        guard !flatMoves.isEmpty else { return }
        if moveIndex >= flatMoves.count {
            moveIndex = 0
            refreshScene()
        }
        isPlaying = true
        playTask = Task { [weak self] in
            guard let self = self else { return }
            while !Task.isCancelled && self.moveIndex < self.flatMoves.count {
                await self.stepForward()
            }
            self.isPlaying = false
        }
    }

    func resetView() {
        if tab == .scan && !scanClassified {
            scene.focus(face: currentScanFace, animated: true)
        } else {
            scene.resetView(animated: true)
        }
    }
}
