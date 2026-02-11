import Foundation
import AppKit

enum KeySender {
    static func send(_ binding: KeyBinding) {
        let env = ProcessInfo.processInfo.environment
        if env["XCODE_RUNNING_FOR_PREVIEWS"] == "1" || env["XCODE_RUNNING_FOR_PLAYGROUNDS"] == "1" {
            // Avoid posting CGEvents from SwiftUI previews
            return
        }
        if binding.mode == .text, !binding.text.isEmpty {
            sendText(binding.text)
            return
        }
        guard let keyCode = KeyMap.keyCode(for: binding.key) else { return }
        let source = CGEventSource(stateID: .combinedSessionState)
        let down = CGEvent(keyboardEventSource: source, virtualKey: keyCode, keyDown: true)
        let up = CGEvent(keyboardEventSource: source, virtualKey: keyCode, keyDown: false)

        if let flags = KeyMap.flags(for: binding.modifiers) {
            down?.flags = flags
            up?.flags = flags
        }

        down?.post(tap: .cghidEventTap)
        if binding.hold {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) {
                up?.post(tap: .cghidEventTap)
            }
        } else {
            up?.post(tap: .cghidEventTap)
        }
    }

    private static func sendText(_ text: String) {
        guard !text.isEmpty else { return }
        guard let source = CGEventSource(stateID: .combinedSessionState) else { return }
        guard let event = CGEvent(keyboardEventSource: source, virtualKey: 0, keyDown: true) else { return }

        let utf16 = Array(text.utf16)
        utf16.withUnsafeBufferPointer { buffer in
            if let base = buffer.baseAddress {
                event.keyboardSetUnicodeString(stringLength: buffer.count, unicodeString: base)
            }
        }
        event.post(tap: .cghidEventTap)
    }
}

enum KeyMap {
    static func keyCode(for key: String) -> CGKeyCode? {
        let normalized = key.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        if normalized.isEmpty { return nil }

        let map: [String: CGKeyCode] = [
            "a": 0, "s": 1, "d": 2, "f": 3, "h": 4, "g": 5, "z": 6, "x": 7,
            "c": 8, "v": 9, "b": 11, "q": 12, "w": 13, "e": 14, "r": 15,
            "y": 16, "t": 17, "1": 18, "2": 19, "3": 20, "4": 21, "6": 22,
            "5": 23, "=": 24, "9": 25, "7": 26, "-": 27, "8": 28, "0": 29,
            "]": 30, "o": 31, "u": 32, "[": 33, "i": 34, "p": 35, "l": 37,
            "j": 38, "'": 39, "k": 40, ";": 41, "\\": 42, ",": 43, "/": 44,
            "n": 45, "m": 46, ".": 47, "`": 50, "tab": 48, "space": 49,
            "return": 36, "enter": 76, "esc": 53, "escape": 53,
            "delete": 51, "backspace": 51, "forwarddelete": 117,
            "left": 123, "right": 124, "down": 125, "up": 126,
            "f1": 122, "f2": 120, "f3": 99, "f4": 118, "f5": 96, "f6": 97,
            "f7": 98, "f8": 100, "f9": 101, "f10": 109, "f11": 103, "f12": 111
        ]

        if let code = map[normalized] {
            return code
        }

        if normalized.count == 1, let scalar = normalized.unicodeScalars.first {
            let ascii = scalar.value
            if (0xF704...0xF70F).contains(ascii) {
                let index = Int(ascii - 0xF704) + 1
                return map["f\(index)"]
            }
            if let unicode = UnicodeScalar(ascii) {
                let char = String(unicode)
                return map[char]
            }
        }

        return nil
    }

    static func flags(for modifiers: [String]) -> CGEventFlags? {
        var flags: CGEventFlags = []
        for mod in modifiers {
            switch mod.lowercased() {
            case "cmd", "command":
                flags.insert(.maskCommand)
            case "ctrl", "control":
                flags.insert(.maskControl)
            case "opt", "option", "alt":
                flags.insert(.maskAlternate)
            case "shift":
                flags.insert(.maskShift)
            default:
                break
            }
        }
        return flags.isEmpty ? nil : flags
    }
}
