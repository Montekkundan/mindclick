import Foundation
import AppKit
import Combine

struct AppInfo: Identifiable, Hashable {
    let id: String
    let name: String
    let bundleId: String
    let icon: NSImage?
}

@MainActor
final class AppCatalog: ObservableObject {
    @Published private(set) var apps: [AppInfo] = []

    init() {
        let env = ProcessInfo.processInfo.environment
        let isPreview = env["XCODE_RUNNING_FOR_PREVIEWS"] == "1" || env["XCODE_RUNNING_FOR_PLAYGROUNDS"] == "1"
        if isPreview {
            apps = []
            return
        }
        Task { await loadApps() }
    }

    func loadApps() async {
        let directories = [
            URL(fileURLWithPath: "/Applications", isDirectory: true),
            URL(fileURLWithPath: "/System/Applications", isDirectory: true),
            FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Applications")
        ]

        var results: [AppInfo] = []
        for dir in directories {
            let urls = (try? FileManager.default.contentsOfDirectory(
                at: dir,
                includingPropertiesForKeys: nil,
                options: [.skipsHiddenFiles]
            )) ?? []

            for url in urls where url.pathExtension == "app" {
                guard let bundle = Bundle(url: url),
                      let bundleId = bundle.bundleIdentifier else { continue }
                let name = bundle.object(forInfoDictionaryKey: "CFBundleDisplayName") as? String
                    ?? bundle.object(forInfoDictionaryKey: "CFBundleName") as? String
                    ?? url.deletingPathExtension().lastPathComponent
                let icon = NSWorkspace.shared.icon(forFile: url.path)
                results.append(AppInfo(id: bundleId, name: name, bundleId: bundleId, icon: icon))
            }
        }

        let unique = Dictionary(grouping: results, by: \.bundleId)
            .compactMap { $0.value.first }
            .sorted { $0.name.lowercased() < $1.name.lowercased() }
        apps = unique
    }
}
