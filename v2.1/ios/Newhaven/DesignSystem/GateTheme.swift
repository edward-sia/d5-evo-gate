import SwiftUI

extension Color {
    private static func pair(_ light: Int, _ dark: Int) -> Color {
        Color(uiColor: UIColor { traits in
            let rgb = traits.userInterfaceStyle == .dark ? dark : light
            return UIColor(red: CGFloat(rgb >> 16) / 255, green: CGFloat(rgb >> 8 & 255) / 255,
                           blue: CGFloat(rgb & 255) / 255, alpha: 1)
        })
    }

    static let paper = pair(0xffffff, 0x19232c)
    static let ink = pair(0x13283c, 0xf4f6fa)
    static let muted = pair(0x536475, 0xb3c0cc)
    static let soft = pair(0xeff3f6, 0x25323d)
    static let linkInk = pair(0x174e81, 0x98ceff)
    static let action = pair(0x123f68, 0xa3d2ff)
    static let actionText = pair(0xffffff, 0x102c46)
    static let good = pair(0x11684e, 0x7ddbb2)
    static let danger = pair(0xab3028, 0xffaaa0)
    static let caution = pair(0x784806, 0xffcf89)
    static let cautionFill = pair(0xfff3db, 0x43341e)
}

struct GateButton: ButtonStyle {
    enum Kind { case primary, large, secondary, link, danger }
    let kind: Kind
    @Environment(\.isEnabled) private var enabled

    init(_ kind: Kind = .primary) { self.kind = kind }

    func makeBody(configuration: Configuration) -> some View {
        let filled = kind == .primary || kind == .large
        configuration.label
            .font((kind == .large ? Font.title3 : .callout).weight(.semibold))
            .multilineTextAlignment(.center)
            .padding(.horizontal, 12).padding(.vertical, 10)
            .frame(maxWidth: .infinity, minHeight: kind == .large ? 76 : filled || kind == .secondary ? 54 : 44)
            .foregroundStyle(filled ? Color.actionText : kind == .danger ? .danger : .linkInk)
            .background(filled ? Color.action : kind == .secondary ? .soft : .clear,
                        in: RoundedRectangle(cornerRadius: 16))
            .contentShape(Rectangle())
            .opacity(enabled ? (configuration.isPressed ? 0.74 : 1) : 0.55)
    }
}

struct Heading: View {
    let title: String
    let detail: String
    init(_ title: String, _ detail: String = "") { self.title = title; self.detail = detail }
    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(title).font(.title.weight(.semibold)).tracking(-0.7).accessibilityAddTraits(.isHeader)
            if !detail.isEmpty { Text(detail).font(.subheadline).foregroundStyle(Color.muted) }
        }
    }
}

struct GateRow: View {
    let title: String
    let icon: String
    var detail = ""
    var value = ""
    var positive = false
    var navigates = true
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 12) {
                Image(systemName: icon).frame(width: 22).accessibilityHidden(true)
                VStack(alignment: .leading, spacing: 3) {
                    Text(title).font(.callout.weight(.semibold))
                    if !detail.isEmpty { Text(detail).font(.subheadline).foregroundStyle(Color.muted) }
                }
                Spacer(minLength: 0)
                if !value.isEmpty { Text(value).font(.subheadline).foregroundStyle(positive ? Color.good : .muted) }
                if navigates { Image(systemName: "chevron.right").accessibilityHidden(true) }
            }
            .multilineTextAlignment(.leading)
            .padding(.vertical, 16).contentShape(Rectangle()).overlay(alignment: .bottom) { Color.muted.opacity(0.22).frame(height: 1) }
        }.buttonStyle(.plain)
    }
}

struct RequestID: View {
    let value: String
    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Request ID").font(.subheadline).foregroundStyle(Color.muted)
            Text(value).font(.body.monospaced().weight(.semibold)).tracking(1).textSelection(.enabled)
                .accessibilityLabel(value.map(String.init).joined(separator: " "))
        }
    }
}
