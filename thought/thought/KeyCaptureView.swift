import SwiftUI
import AppKit

struct KeyCaptureView: NSViewRepresentable {
    let isActive: Bool
    let onKey: (String, [String]) -> Void
    let onCancel: () -> Void

    func makeNSView(context: Context) -> KeyCaptureNSView {
        let view = KeyCaptureNSView()
        view.onKey = onKey
        view.onCancel = onCancel
        return view
    }

    func updateNSView(_ nsView: KeyCaptureNSView, context: Context) {
        nsView.onKey = onKey
        nsView.onCancel = onCancel
        if isActive {
            nsView.window?.makeFirstResponder(nsView)
        }
    }
}

final class KeyCaptureNSView: NSView {
    var onKey: ((String, [String]) -> Void)?
    var onCancel: (() -> Void)?

    override var acceptsFirstResponder: Bool { true }

    override func keyDown(with event: NSEvent) {
        if event.keyCode == 53 { // Escape
            onCancel?()
            return
        }

        let modifiers = modifierLabels(from: event.modifierFlags)

        switch event.keyCode {
        case 48:
            onKey?("tab", modifiers)
            return
        case 36:
            onKey?("return", modifiers)
            return
        case 49:
            onKey?("space", modifiers)
            return
        case 51:
            onKey?("delete", modifiers)
            return
        case 117:
            onKey?("forwarddelete", modifiers)
            return
        case 123:
            onKey?("left", modifiers)
            return
        case 124:
            onKey?("right", modifiers)
            return
        case 125:
            onKey?("down", modifiers)
            return
        case 126:
            onKey?("up", modifiers)
            return
        case 122:
            onKey?("f1", modifiers)
            return
        case 120:
            onKey?("f2", modifiers)
            return
        case 99:
            onKey?("f3", modifiers)
            return
        case 118:
            onKey?("f4", modifiers)
            return
        case 96:
            onKey?("f5", modifiers)
            return
        case 97:
            onKey?("f6", modifiers)
            return
        case 98:
            onKey?("f7", modifiers)
            return
        case 100:
            onKey?("f8", modifiers)
            return
        case 101:
            onKey?("f9", modifiers)
            return
        case 109:
            onKey?("f10", modifiers)
            return
        case 103:
            onKey?("f11", modifiers)
            return
        case 111:
            onKey?("f12", modifiers)
            return
        default:
            break
        }

        if let chars = event.charactersIgnoringModifiers, !chars.isEmpty {
            let raw = String(chars.prefix(1))
            onKey?(raw.lowercased(), modifiers)
            return
        }

        onCancel?()
    }

    private func modifierLabels(from flags: NSEvent.ModifierFlags) -> [String] {
        var result: [String] = []
        if flags.contains(.command) { result.append("cmd") }
        if flags.contains(.control) { result.append("ctrl") }
        if flags.contains(.option) { result.append("opt") }
        if flags.contains(.shift) { result.append("shift") }
        return result
    }
}
