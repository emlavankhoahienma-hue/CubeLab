import SwiftUI

struct RootView: View {
    @StateObject private var model = AppModel()
    @State private var showCFOPConfig = false

    var body: some View {
        VStack(spacing: 0) {
            topBar
            Divider().overlay(Theme.hairline)
            viewportArea
            Divider().overlay(Theme.hairline)
            bottomDeck
        }
        .background(Theme.background.ignoresSafeArea())
        .sheet(isPresented: $showCFOPConfig) {
            CFOPSettingsSheet(settings: $model.settings) {
                if model.result != nil {
                    model.solve()
                }
            }
        }
    }

    // MARK: - Thanh trên cùng

    private var topBar: some View {
        HStack(spacing: 10) {
            Text("CubeLab")
                .font(.system(size: 17, weight: .semibold))
                .foregroundColor(Theme.textPrimary)

            Picker("Kích thước", selection: Binding(
                get: { model.kind },
                set: { model.setKind($0) }
            )) {
                ForEach(CubeKind.allCases) { k in
                    Text(k.rawValue).tag(k)
                }
            }
            .pickerStyle(.segmented)
            .frame(width: 112)

            Spacer()

            Button {
                model.scramble()
            } label: {
                Text("Tráo")
            }
            .buttonStyle(SecondaryButtonStyle())

            Button {
                model.resetCube()
            } label: {
                Text("Đặt lại")
            }
            .buttonStyle(SecondaryButtonStyle())

            Button {
                model.resetView()
            } label: {
                Image(systemName: "arrow.counterclockwise")
            }
            .buttonStyle(SecondaryButtonStyle())
            .accessibilityLabel("Đưa về góc chuẩn")
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 8)
        .background(Theme.surface)
    }

    // MARK: - Khung nhìn 3D + Camera quét

    private var viewportArea: some View {
        ZStack(alignment: .top) {
            if model.tab == .scan && model.isScanning {
                VStack(spacing: 0) {
                    ZStack(alignment: .topTrailing) {
                        CameraPreview(session: model.camera.session)
                        ScanGridOverlay(n: model.n, progress: model.scanProgress)
                        CubeSceneView(controller: model.scene) { idx in
                            model.tapSticker(idx)
                        }
                        .frame(width: 120, height: 120)
                        .background(Theme.background)
                        .overlay(
                            Rectangle()
                                .stroke(Theme.hairline, lineWidth: 0.5)
                        )
                        .padding(10)
                    }
                }
            } else {
                CubeSceneView(controller: model.scene) { idx in
                    model.tapSticker(idx)
                }
            }

            if model.tab == .solve, let res = model.result {
                solveStatusHUD(res)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    private func solveStatusHUD(_ res: CLBSolveResult) -> some View {
        HStack {
            if model.moveIndex < model.flatMoves.count {
                let current = model.flatMoves[model.moveIndex]
                Text(current.name)
                    .font(.system(size: 20, weight: .bold, design: .monospaced))
                    .foregroundColor(Theme.textPrimary)
                    .padding(.horizontal, 12)
                    .padding(.vertical, 6)
                    .background(Theme.surfaceRaised)
                    .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
            } else if !model.flatMoves.isEmpty {
                Text("Hoàn tất")
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundColor(Theme.textPrimary)
                    .padding(.horizontal, 10)
                    .padding(.vertical, 6)
                    .background(Theme.surfaceRaised)
                    .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
            }

            Spacer()

            Text("\(model.moveIndex)/\(model.flatMoves.count) HTM · \(Int(res.solveMs.rounded())) ms")
                .font(.system(size: 12, weight: .medium, design: .monospaced))
                .monospacedDigit()
                .foregroundColor(Theme.textSecondary)
                .padding(.horizontal, 10)
                .padding(.vertical, 6)
                .background(Theme.surfaceRaised)
                .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
        }
        .padding(.horizontal, 14)
        .padding(.top, 10)
    }

    // MARK: - Bảng điều khiển dưới

    private var bottomDeck: some View {
        VStack(spacing: 12) {
            Picker("Chế độ", selection: Binding(
                get: { model.tab },
                set: { model.selectTab($0) }
            )) {
                ForEach(PanelTab.allCases) { t in
                    Text(t.rawValue).tag(t)
                }
            }
            .pickerStyle(.segmented)

            switch model.tab {
            case .scan:
                scanPanel
            case .paint:
                paintPanel
            case .solve:
                solvePanel
            }
        }
        .padding(14)
        .background(Theme.surface)
    }

    // MARK: - Tab Quét

    private var scanPanel: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text(model.scanInstruction)
                .font(.system(size: 13))
                .foregroundColor(Theme.textSecondary)
                .fixedSize(horizontal: false, vertical: true)

            HStack(spacing: 6) {
                ForEach(0..<6, id: \.self) { step in
                    let faceIdx = AppModel.scanOrder[step]
                    let captured = model.scanLabs[faceIdx] != nil
                    let isCurrent = !model.scanClassified && model.scanStep == step
                    Button {
                        model.rescanFace(step: step)
                    } label: {
                        Text(Theme.faceLetters[faceIdx])
                            .font(.system(size: 13, weight: .semibold, design: .monospaced))
                            .frame(maxWidth: .infinity, minHeight: 40)
                            .foregroundColor(isCurrent ? .black : Theme.textPrimary)
                            .background(isCurrent ? Color.white : (captured ? Theme.surfaceRaised : Theme.background))
                            .overlay(
                                RoundedRectangle(cornerRadius: 8, style: .continuous)
                                    .stroke(Theme.hairline, lineWidth: 0.5)
                            )
                            .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                    }
                    .accessibilityLabel("Quét mặt \(Theme.faceLetters[faceIdx])")
                }
            }

            if let msg = model.scanMessage {
                Text(msg)
                    .font(.system(size: 12))
                    .foregroundColor(model.scanClassified ? Theme.textSecondary : Theme.danger)
            }

            HStack(spacing: 10) {
                if model.isScanning {
                    Button("Dừng quét") {
                        model.stopScanning()
                    }
                    .buttonStyle(SecondaryButtonStyle())
                    .frame(maxWidth: .infinity)
                } else {
                    Button(model.scanClassified ? "Quét lại 6 mặt" : "Bắt đầu quét") {
                        model.startScanning()
                    }
                    .buttonStyle(PrimaryButtonStyle())
                }

                if model.scanClassified {
                    Button("Giải ngay") {
                        model.selectTab(.solve)
                        model.solve()
                    }
                    .buttonStyle(SecondaryButtonStyle())
                }
            }
        }
    }

    // MARK: - Tab Tô màu

    private var paintPanel: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 8) {
                ForEach(0..<6, id: \.self) { colorId in
                    let selected = model.paintColor == colorId
                    Button {
                        model.paintColor = colorId
                        Haptics.select()
                    } label: {
                        RoundedRectangle(cornerRadius: 8, style: .continuous)
                            .fill(Theme.stickerColor(colorId))
                            .frame(maxWidth: .infinity, minHeight: 44, maxHeight: 44)
                            .overlay(
                                RoundedRectangle(cornerRadius: 8, style: .continuous)
                                    .stroke(selected ? Color.white : Theme.hairline, lineWidth: selected ? 2.5 : 0.5)
                            )
                    }
                    .accessibilityLabel("Màu \(Theme.faceLetters[colorId])")
                }
            }

            if let diag = model.validationMessage {
                Text(diag)
                    .font(.system(size: 12))
                    .foregroundColor(Theme.danger)
            } else {
                Text("Trạng thái hợp lệ. Chạm vào ô trên khối 3D để đổi màu.")
                    .font(.system(size: 12))
                    .foregroundColor(Theme.textSecondary)
            }

            Button("Chuyển sang Giải") {
                model.selectTab(.solve)
                model.solve()
            }
            .buttonStyle(PrimaryButtonStyle(enabled: model.validationMessage == nil))
            .disabled(model.validationMessage != nil)
        }
    }

    // MARK: - Tab Giải

    private var solvePanel: some View {
        VStack(alignment: .leading, spacing: 10) {
            let methods = (model.kind == .cube3) ? SolveCatalog.methods3 : SolveCatalog.methods2
            HStack(spacing: 8) {
                Picker("Phương pháp", selection: Binding(
                    get: { model.settings.method },
                    set: {
                        model.settings.method = $0
                        if model.result != nil { model.solve() }
                    }
                )) {
                    ForEach(methods) { m in
                        Text(m.title).tag(m.id)
                    }
                }
                .pickerStyle(.segmented)

                if model.kind == .cube3 && model.settings.method == 1 {
                    Button {
                        showCFOPConfig = true
                    } label: {
                        Image(systemName: "slider.horizontal.3")
                    }
                    .buttonStyle(SecondaryButtonStyle())
                    .accessibilityLabel("Cấu hình CFOP")
                }
            }

            if let err = model.solveError {
                Text(err)
                    .font(.system(size: 12))
                    .foregroundColor(Theme.danger)
            }

            if let res = model.result, !model.flatMoves.isEmpty {
                stageChips(res)
                moveScrubber
                playbackControls
            } else if model.result != nil {
                Text("Khối đã ở trạng thái hoàn chỉnh (0 bước).")
                    .font(.system(size: 13))
                    .foregroundColor(Theme.textSecondary)
            }

            if model.isSolving {
                Button("Huỷ tìm kiếm") {
                    model.cancelSolve()
                }
                .buttonStyle(SecondaryButtonStyle())
                .frame(maxWidth: .infinity)
            } else {
                Button(model.result == nil ? "Giải khối" : "Giải lại") {
                    model.solve()
                }
                .buttonStyle(PrimaryButtonStyle(enabled: model.validationMessage == nil))
                .disabled(model.validationMessage != nil)
            }
        }
    }

    private func stageChips(_ res: CLBSolveResult) -> some View {
        ScrollView(.horizontal, showsIndicators: false) {
            HStack(spacing: 6) {
                ForEach(Array(res.stages.enumerated()), id: \.offset) { idx, stage in
                    let startIdx = idx < model.stageStarts.count ? model.stageStarts[idx] : 0
                    let active = model.moveIndex < model.flatMoves.count && model.flatMoves[model.moveIndex].stage == idx
                    Button {
                        model.jump(to: startIdx)
                    } label: {
                        Text("\(stage.name) (\(stage.htm))")
                            .font(.system(size: 12, weight: .medium))
                            .foregroundColor(active ? .black : Theme.textPrimary)
                            .padding(.horizontal, 10)
                            .padding(.vertical, 6)
                            .background(active ? Color.white : Theme.surfaceRaised)
                            .clipShape(RoundedRectangle(cornerRadius: 7, style: .continuous))
                    }
                }
            }
        }
    }

    private var moveScrubber: some View {
        ScrollViewReader { proxy in
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 4) {
                    ForEach(model.flatMoves) { mv in
                        let isCurrent = mv.id == model.moveIndex
                        let isDone = mv.id < model.moveIndex
                        Button {
                            model.jump(to: mv.id)
                        } label: {
                            Text(mv.name)
                                .font(.system(size: 14, weight: isCurrent ? .bold : .medium, design: .monospaced))
                                .foregroundColor(isCurrent ? .black : (isDone ? Theme.textHint : Theme.textPrimary))
                                .padding(.horizontal, 8)
                                .padding(.vertical, 6)
                                .background(isCurrent ? Color.white : Theme.surfaceRaised)
                                .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
                        }
                        .id(mv.id)
                    }
                }
            }
            .onChange(of: model.moveIndex) { newIdx in
                withAnimation(.easeOut(duration: 0.15)) {
                    proxy.scrollTo(newIdx, anchor: .center)
                }
            }
        }
    }

    private var playbackControls: some View {
        HStack(spacing: 8) {
            Button {
                model.manualStep(forward: false)
            } label: {
                Image(systemName: "backward.frame.fill")
            }
            .buttonStyle(SecondaryButtonStyle())
            .disabled(model.moveIndex == 0)
            .accessibilityLabel("Bước trước")

            Button {
                model.togglePlay()
            } label: {
                Label(model.isPlaying ? "Tạm dừng" : "Chạy", systemImage: model.isPlaying ? "pause.fill" : "play.fill")
                    .frame(maxWidth: .infinity)
            }
            .buttonStyle(SecondaryButtonStyle())

            Button {
                model.manualStep(forward: true)
            } label: {
                Image(systemName: "forward.frame.fill")
            }
            .buttonStyle(SecondaryButtonStyle())
            .disabled(model.moveIndex >= model.flatMoves.count)
            .accessibilityLabel("Bước sau")

            Picker("Tốc độ", selection: $model.speed) {
                Text("0.5×").tag(0.5)
                Text("1×").tag(1.0)
                Text("1.5×").tag(1.5)
                Text("2.5×").tag(2.5)
            }
            .pickerStyle(.menu)
            .tint(Theme.textPrimary)
        }
    }
}

// MARK: - Sheet cấu hình CFOP

private struct CFOPSettingsSheet: View {
    @Binding var settings: SolveSettings
    var onApply: () -> Void
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            Form {
                Section("Cross & F2L") {
                    Picker("Cross", selection: $settings.cross) {
                        ForEach(SolveCatalog.cross) { c in Text(c.title).tag(c.id) }
                    }
                    Picker("Kỹ thuật F2L", selection: $settings.f2l) {
                        ForEach(SolveCatalog.f2l) { c in Text(c.title).tag(c.id) }
                    }
                    Picker("Hướng màu", selection: $settings.neutrality) {
                        ForEach(SolveCatalog.neutrality) { c in Text(c.title).tag(c.id) }
                    }
                }

                Section("Last Slot & Last Layer") {
                    Picker("Last Slot", selection: $settings.lastSlot) {
                        ForEach(SolveCatalog.lastSlot) { c in Text(c.title).tag(c.id) }
                    }
                    Picker("Last Layer", selection: $settings.lastLayer) {
                        ForEach(SolveCatalog.lastLayer) { c in Text(c.title).tag(c.id) }
                    }
                }
            }
            .navigationTitle("Cấu hình CFOP")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("Xong") {
                        onApply()
                        dismiss()
                    }
                }
            }
        }
        .preferredColorScheme(.dark)
    }
}
