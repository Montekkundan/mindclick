import SwiftUI

struct KeybindRow: View {
    let title: String
    @Binding var binding: KeyBinding
    @State private var isRecording: Bool = false
    private let titleColumnWidth: CGFloat = 150

    var body: some View {
        HStack(alignment: .center, spacing: 12) {
            VStack(alignment: .leading, spacing: 2) {
                Text(title)
                    .font(.headline)
                    .lineLimit(1)
                Text(binding.mode == .text ? "Text mode" : "Tap mode")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
            }
            .frame(width: titleColumnWidth, alignment: .leading)
            .layoutPriority(1)

            Spacer(minLength: 8)
            Picker("Mode", selection: $binding.mode) {
                Text("Key").tag(BindingMode.key)
                Text("Text").tag(BindingMode.text)
            }
            .labelsHidden()
            .frame(width: 88)

            if binding.mode == .key {
                VStack(spacing: 4) {
                    TextField("Key", text: .constant(displayKey))
                        .textFieldStyle(.roundedBorder)
                        .frame(width: 140)
                        .disabled(true)
                    if isRecording {
                        Text("Listening…")
                            .font(.caption2)
                            .foregroundStyle(.secondary)
                    }
                }
                Button(isRecording ? "Stop" : "Record") {
                    isRecording.toggle()
                }
                .buttonStyle(.bordered)
                .frame(width: 78)
            } else {
                TextField("Text", text: $binding.text, axis: .horizontal)
                    .textFieldStyle(.roundedBorder)
                    .lineLimit(1)
                    .frame(minWidth: 180, maxWidth: 360)
            }
        }
        .background(
            KeyCaptureView(
                isActive: isRecording,
                onKey: { key, modifiers in
                    binding.key = key
                    binding.modifiers = modifiers
                    binding.hold = false
                    isRecording = false
                },
                onCancel: {
                    isRecording = false
                }
            )
            .frame(width: 0, height: 0)
        )
        .onChange(of: binding.mode) { _, newValue in
            binding.hold = false
            if newValue == .text {
                isRecording = false
            }
        }
    }

    private var displayKey: String {
        let prettyKey = friendlyKeyLabel(binding.key)
        let mods = binding.modifiers.joined(separator: "+").uppercased()
        if mods.isEmpty { return prettyKey }
        return "\(mods)+\(prettyKey)"
    }

    private func friendlyKeyLabel(_ rawKey: String) -> String {
        let key = rawKey.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        if key.count == 1, let scalar = key.unicodeScalars.first, (0xF704...0xF70F).contains(scalar.value) {
            return "f\(Int(scalar.value - 0xF704) + 1)"
        }
        return key
    }
}

#Preview {
    KeybindRow(
        title: "Focus",
        binding: .constant(KeyBinding(key: "w", hold: false))
    )
    .padding()
}
