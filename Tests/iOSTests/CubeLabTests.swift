import XCTest
@testable import CubeLab

final class CubeLabTests: XCTestCase {
    private func databasePath() -> String? {
        Bundle.main.path(forResource: "algs", ofType: "bin")
    }

    func testDatabaseLoadedAndValid() throws {
        let path = try XCTUnwrap(databasePath(), "algs.bin must be bundled in CubeLab.app")
        let engine = CLBSolverEngine(databasePath: path)
        XCTAssertTrue(engine.isDatabaseLoaded)
        XCTAssertGreaterThan(engine.loadedEntryCount, 5000)
    }

    func testEndToEndWiringAll3x3And2x2Modes() throws {
        let path = try XCTUnwrap(databasePath())
        let engine = CLBSolverEngine(databasePath: path)
        let scramble3 = engine.generateScramble2x2(false, seed: 42)
        XCTAssertEqual(scramble3.stickers.count, 54)

        let modes3: [(CLBSolveMode, CLBCrossOption, CLBF2LOption, CLBLastSlotOption, CLBLastLayerOption)] = [
            (.kociembaOptimal, .standard, .standard, .auto, .OLLPLL),
            (.cfop, .standard, .standard, .auto, .OLLPLL),
            (.cfop, .xCross, .keyhole, .auto, .twoLookOLLPLL),
            (.cfop, .xxCross, .multislotting, .zbls, .ZBLL),
            (.cfop, .xxxCross, .pseudoSlotting, .auto, .oneLLL),
            (.cfop, .standard, .edgeControl, .WV, .COLLEPLL),
            (.cfop, .standard, .standard, .SV, .OLLCP),
            (.cfop, .standard, .standard, .VLS, .twoGLL),
            (.cfop, .standard, .standard, .OLS, .ELL),
            (.cfop, .standard, .standard, .VHLS, .OLLPLL),
            (.cfop, .standard, .standard, .CLS, .OLLPLL),
            (.roux, .standard, .standard, .auto, .OLLPLL)
        ]

        for (m, c, f, ls, ll) in modes3 {
            let opts = CLBSolveOptions()
            opts.mode = m
            opts.cross = c
            opts.f2l = f
            opts.lastSlot = ls
            opts.lastLayer = ll
            opts.colorNeutrality = .sixColor
            opts.timeBudgetMs = 600
            let res = engine.solve3x3(withStickers: scramble3.stickers, options: opts, cancelToken: nil)
            XCTAssertTrue(res.success, "Failed mode \(m.rawValue) / cross \(c.rawValue) / ll \(ll.rawValue): \(res.errorVi)")
            XCTAssertTrue(res.verified)
        }

        let scramble2 = engine.generateScramble2x2(true, seed: 99)
        XCTAssertEqual(scramble2.stickers.count, 24)
        for m2 in [CLBSolveMode.cube2x2Optimal, .cube2x2Ortega, .cube2x2CLL] {
            let opts = CLBSolveOptions()
            opts.mode = m2
            let res = engine.solve2x2(withStickers: scramble2.stickers, options: opts, cancelToken: nil)
            XCTAssertTrue(res.success, "Failed 2x2 mode \(m2.rawValue): \(res.errorVi)")
            XCTAssertTrue(res.verified)
        }
    }

    func testNoRetainCyclesOnEngineVisionAndSceneController() {
        weak var weakEngine: CLBSolverEngine?
        weak var weakVision: CLBVisionEngine?
        weak var weakToken: CLBCancelToken?
        weak var weakScene: CubeSceneController?

        for _ in 0..<25 {
            autoreleasepool {
                let engine = CLBSolverEngine(databasePath: databasePath())
                let vision = CLBVisionEngine()
                let token = CLBCancelToken()
                weakEngine = engine
                weakVision = vision
                weakToken = token

                let sc = engine.generateScramble2x2(false, seed: 7)
                let opts = CLBSolveOptions()
                opts.mode = .kociembaOptimal
                let res = engine.solve3x3(withStickers: sc.stickers, options: opts, cancelToken: token)
                XCTAssertTrue(res.success)
                _ = vision.deltaE(from: CLBLabSample(l: 90, a: 0, b: 0), to: CLBLabSample(l: 50, a: 40, b: 30))
            }
        }
        XCTAssertNil(weakEngine)
        XCTAssertNil(weakVision)
        XCTAssertNil(weakToken)

        let exp = expectation(description: "MainActor CubeSceneController teardown")
        Task { @MainActor in
            autoreleasepool {
                let ctrl = CubeSceneController()
                weakScene = ctrl
                ctrl.build(n: 2)
                ctrl.build(n: 3)
            }
            XCTAssertNil(weakScene)
            exp.fulfill()
        }
        wait(for: [exp], timeout: 5.0)
    }
}
