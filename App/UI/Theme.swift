import SwiftUI
import UIKit

enum Theme {
    static let background = Color(red: 0, green: 0, blue: 0)
    static let surface = Color(red: 0.078, green: 0.078, blue: 0.086)
    static let surfaceRaised = Color(red: 0.110, green: 0.110, blue: 0.118)
    static let hairline = Color.white.opacity(0.10)
    static let textPrimary = Color.white
    static let textSecondary = Color.white.opacity(0.62)
    static let textHint = Color.white.opacity(0.38)
    static let danger = Color(red: 1.0, green: 0.35, blue: 0.33)

    /// Màu hiển thị cho 6 vị trí mặt U,R,F,D,L,B (chỉ là bảng màu hiển thị).
    static let stickerUIColors: [UIColor] = [
        UIColor(red: 0.96, green: 0.96, blue: 0.96, alpha: 1),  // U trắng
        UIColor(red: 0.80, green: 0.10, blue: 0.12, alpha: 1),  // R đỏ
        UIColor(red: 0.00, green: 0.60, blue: 0.27, alpha: 1),  // F xanh lá
        UIColor(red: 0.99, green: 0.84, blue: 0.00, alpha: 1),  // D vàng
        UIColor(red: 1.00, green: 0.45, blue: 0.00, alpha: 1),  // L cam
        UIColor(red: 0.00, green: 0.32, blue: 0.80, alpha: 1)   // B xanh dương
    ]
    static let unknownSticker = UIColor(white: 0.23, alpha: 1)

    static func stickerColor(_ id: Int) -> Color {
        guard id >= 0 && id < 6 else { return Color(unknownSticker) }
        return Color(stickerUIColors[id])
    }

    static let faceLetters = ["U", "R", "F", "D", "L", "B"]
}

struct PrimaryButtonStyle: ButtonStyle {
    var enabled: Bool = true
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 16, weight: .semibold))
            .foregroundColor(.black)
            .frame(maxWidth: .infinity, minHeight: 44)
            .background(Color.white.opacity(enabled ? (configuration.isPressed ? 0.8 : 1) : 0.3))
            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
    }
}

struct SecondaryButtonStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 15, weight: .medium))
            .foregroundColor(Theme.textPrimary)
            .frame(minWidth: 44, minHeight: 44)
            .padding(.horizontal, 12)
            .background(Theme.surfaceRaised.opacity(configuration.isPressed ? 0.6 : 1))
            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
    }
}

enum Haptics {
    static func tap() { UIImpactFeedbackGenerator(style: .light).impactOccurred() }
    static func select() { UISelectionFeedbackGenerator().selectionChanged() }
    static func success() { UINotificationFeedbackGenerator().notificationOccurred(.success) }
    static func failure() { UINotificationFeedbackGenerator().notificationOccurred(.error) }
}

func uiColor(lab l: Float, a: Float, b: Float) -> UIColor {
    let fy = (l + 16) / 116
    let fx = fy + a / 500
    let fz = fy - b / 200
    func finv(_ t: Float) -> Float {
        let d: Float = 6.0 / 29.0
        return t > d ? t * t * t : 3 * d * d * (t - 4.0 / 29.0)
    }
    let x = 0.95047 * finv(fx)
    let y = finv(fy)
    let z = 1.08883 * finv(fz)
    let rl = 3.2404542 * x - 1.5371385 * y - 0.4985314 * z
    let gl = -0.9692660 * x + 1.8760108 * y + 0.0415560 * z
    let bl = 0.0556434 * x - 0.2040259 * y + 1.0572252 * z
    func gamma(_ v: Float) -> CGFloat {
        let c = min(max(v, 0), 1)
        let s = c <= 0.0031308 ? 12.92 * c : 1.055 * powf(c, 1 / 2.4) - 0.055
        return CGFloat(min(max(s, 0), 1))
    }
    return UIColor(red: gamma(rl), green: gamma(gl), blue: gamma(bl), alpha: 1)
}
