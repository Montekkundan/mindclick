import SwiftUI

struct OverrideRow: View {
    let overrideItem: AppOverride
    let isActive: Bool
    let onEdit: () -> Void
    let onDelete: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                if let icon = appIcon {
                    Image(nsImage: icon)
                        .resizable()
                        .frame(width: 28, height: 28)
                        .cornerRadius(6)
                }
                VStack(alignment: .leading, spacing: 2) {
                    Text(overrideItem.appName)
                        .font(.headline)
                    Text(overrideItem.bundleId)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }
                Spacer()
                if isActive {
                    Label("Active", systemImage: "bolt.fill")
                        .labelStyle(.titleOnly)
                        .padding(.horizontal, 10)
                        .padding(.vertical, 4)
                        .background(Color.accentColor.opacity(0.2))
                        .clipShape(Capsule())
                }
            }
            HStack(spacing: 16) {
                bindingTag(title: "Focus", binding: overrideItem.bindings.focus)
                bindingTag(title: "Double", binding: overrideItem.bindings.doubleBlink)
                bindingTag(title: "Triple", binding: overrideItem.bindings.tripleBlink)
            }
            HStack(spacing: 8) {
                Button("Edit", action: onEdit)
                    .buttonStyle(.bordered)
                Button("Delete", action: onDelete)
                    .buttonStyle(.bordered)
            }
        }
        .padding(10)
        .background(Color(nsColor: .windowBackgroundColor).opacity(0.35))
        .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
    }

    private var appIcon: NSImage? {
        guard let url = NSWorkspace.shared.urlForApplication(withBundleIdentifier: overrideItem.bundleId) else {
            return nil
        }
        return NSWorkspace.shared.icon(forFile: url.path)
    }

    private func bindingTag(title: String, binding: KeyBinding) -> some View {
        HStack(spacing: 6) {
            Text(title)
                .font(.caption)
                .foregroundStyle(.secondary)
            Text(keySummary(binding))
                .font(.caption2)
                .padding(.horizontal, 6)
                .padding(.vertical, 2)
                .background(Color.secondary.opacity(0.2))
                .clipShape(Capsule())
        }
    }

    private func keySummary(_ binding: KeyBinding) -> String {
        if binding.mode == .text {
            return binding.text.isEmpty ? "TEXT" : "TEXT"
        }

        let key = friendlyKeyLabel(binding.key)
        guard !binding.modifiers.isEmpty else { return key }
        return "\(binding.modifiers.joined(separator: "+").uppercased())+\(key)"
    }

    private func friendlyKeyLabel(_ rawKey: String) -> String {
        let key = rawKey.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        switch key {
        case "space": return "SPACE"
        case "tab": return "TAB"
        case "return": return "RETURN"
        case "enter": return "ENTER"
        case "left": return "LEFT"
        case "right": return "RIGHT"
        case "up": return "UP"
        case "down": return "DOWN"
        default: break
        }

        if key.hasPrefix("f"), Int(key.dropFirst()) != nil {
            return key.uppercased()
        }

        if key.count == 1, let scalar = key.unicodeScalars.first, (0xF704...0xF70F).contains(scalar.value) {
            return "F\(Int(scalar.value - 0xF704) + 1)"
        }

        return key.uppercased()
    }
}
