import Foundation

enum ActionType: String, CaseIterable, Codable {
    case focus
    case doubleBlink
    case tripleBlink
}

enum BindingMode: String, Codable, Hashable {
    case key
    case text
}

struct KeyBinding: Codable, Hashable {
    var key: String
    var hold: Bool
    var mode: BindingMode
    var text: String
    var modifiers: [String]

    init(key: String, hold: Bool, mode: BindingMode = .key, text: String = "", modifiers: [String] = []) {
        self.key = key
        self.hold = hold
        self.mode = mode
        self.text = text
        self.modifiers = modifiers
    }

    init(from decoder: Decoder) throws {
        let container = try decoder.container(keyedBy: CodingKeys.self)
        key = try container.decodeIfPresent(String.self, forKey: .key) ?? "w"
        hold = try container.decodeIfPresent(Bool.self, forKey: .hold) ?? false
        mode = try container.decodeIfPresent(BindingMode.self, forKey: .mode) ?? .key
        text = try container.decodeIfPresent(String.self, forKey: .text) ?? ""
        modifiers = try container.decodeIfPresent([String].self, forKey: .modifiers) ?? []
    }
}

struct BindingSet: Codable, Hashable {
    var focus: KeyBinding
    var doubleBlink: KeyBinding
    var tripleBlink: KeyBinding

    func binding(for action: ActionType) -> KeyBinding {
        switch action {
        case .focus: return focus
        case .doubleBlink: return doubleBlink
        case .tripleBlink: return tripleBlink
        }
    }

    static let defaultBindings = BindingSet(
        focus: KeyBinding(key: "w", hold: false),
        doubleBlink: KeyBinding(key: "a", hold: false),
        tripleBlink: KeyBinding(key: "f", hold: false)
    )
}

struct AppOverride: Identifiable, Codable, Hashable {
    var id: UUID = UUID()
    var appName: String
    var bundleId: String
    var bindings: BindingSet
}

struct AppConfig: Codable {
    var detectionEnabled: Bool
    var globalBindings: BindingSet
    var overrides: [AppOverride]
}
