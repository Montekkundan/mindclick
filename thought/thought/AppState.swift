import Foundation
import AppKit
import SwiftUI
import Combine

@MainActor
final class AppState: ObservableObject {
    @Published var detectionEnabled: Bool {
        didSet { save() }
    }
    @Published var globalBindings: BindingSet {
        didSet { save() }
    }
    @Published var overrides: [AppOverride] {
        didSet { save() }
    }
    @Published private(set) var activeBundleId: String? = nil

    private let storageKey = "ThoughtControlConfig"
    private var frontmostTimer: Timer?

    init() {
        let env = ProcessInfo.processInfo.environment
        let isPreview = env["XCODE_RUNNING_FOR_PREVIEWS"] == "1" || env["XCODE_RUNNING_FOR_PLAYGROUNDS"] == "1"

        if isPreview {
            detectionEnabled = true
            globalBindings = BindingSet.defaultBindings
            overrides = []
            activeBundleId = nil
            return
        }
        if let data = UserDefaults.standard.data(forKey: storageKey),
           let decoded = try? JSONDecoder().decode(AppConfig.self, from: data) {
            detectionEnabled = decoded.detectionEnabled
            globalBindings = Self.normalized(decoded.globalBindings)
            overrides = decoded.overrides.map(Self.normalized)
        } else {
            detectionEnabled = false
            globalBindings = BindingSet.defaultBindings
            overrides = []
        }
        updateFrontmost()
        frontmostTimer = Timer.scheduledTimer(withTimeInterval: 1.0, repeats: true) { [weak self] _ in
            self?.updateFrontmost()
        }
    }

    var activeProfileDescription: String {
        if let bundleId = activeBundleId,
           let overrideItem = overrides.first(where: { $0.bundleId == bundleId }) {
            return "Active: \(overrideItem.appName) (\(overrideItem.bundleId))"
        }
        return "Active: Global profile"
    }

    func trigger(_ action: ActionType) {
        guard detectionEnabled else { return }
        let binding = resolvedBindings().binding(for: action)
        KeySender.send(binding)
    }

    func deleteOverride(_ overrideItem: AppOverride) {
        overrides.removeAll { $0.id == overrideItem.id }
    }

    func upsertOverride(_ overrideItem: AppOverride) {
        let clean = Self.normalized(overrideItem)
        if let index = overrides.firstIndex(where: { $0.id == overrideItem.id }) {
            overrides[index] = clean
        } else {
            overrides.append(clean)
        }
    }

    func resolvedBindings() -> BindingSet {
        if let bundleId = activeBundleId,
           let overrideItem = overrides.first(where: { $0.bundleId == bundleId }) {
            return overrideItem.bindings
        }
        return globalBindings
    }

    private func updateFrontmost() {
        activeBundleId = NSWorkspace.shared.frontmostApplication?.bundleIdentifier
    }

    private func save() {
        let config = AppConfig(
            detectionEnabled: detectionEnabled,
            globalBindings: Self.normalized(globalBindings),
            overrides: overrides.map(Self.normalized)
        )
        if let data = try? JSONEncoder().encode(config) {
            UserDefaults.standard.set(data, forKey: storageKey)
        }
    }

    private static func normalized(_ binding: KeyBinding) -> KeyBinding {
        var copy = binding
        copy.hold = false
        return copy
    }

    private static func normalized(_ set: BindingSet) -> BindingSet {
        BindingSet(
            focus: normalized(set.focus),
            doubleBlink: normalized(set.doubleBlink),
            tripleBlink: normalized(set.tripleBlink)
        )
    }

    private static func normalized(_ item: AppOverride) -> AppOverride {
        AppOverride(
            id: item.id,
            appName: item.appName,
            bundleId: item.bundleId,
            bindings: normalized(item.bindings)
        )
    }
}
