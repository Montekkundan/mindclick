import SwiftUI
import AppKit

struct OverrideEditorView: View {
    @ObservedObject var state: AppState
    var initial: AppOverride?
    @Binding var isPresented: Bool

    @StateObject private var catalog = AppCatalog()
    @State private var appName: String = ""
    @State private var bundleId: String = ""
    @State private var bindings: BindingSet = .defaultBindings
    @State private var searchText: String = ""
    @State private var selectedAppId: String? = nil
    @State private var selectedAppCache: AppInfo? = nil

    var body: some View {
        VStack(spacing: 16) {
            Text(initial == nil ? "Add Override" : "Edit Override")
                .font(.title2)
                .fontWeight(.semibold)

            VStack(spacing: 12) {
                HStack {
                    Text("Select App")
                        .font(.headline)
                    Spacer()
                    Button("Frontmost") {
                        if let app = NSWorkspace.shared.frontmostApplication,
                           let bundleId = app.bundleIdentifier {
                            appName = app.localizedName ?? "Frontmost App"
                            self.bundleId = bundleId
                            selectedAppId = bundleId
                            selectedAppCache = AppInfo(
                                id: bundleId,
                                name: appName,
                                bundleId: bundleId,
                                icon: app.icon
                            )
                        }
                    }
                    .buttonStyle(.bordered)
                }

                TextField("Search apps", text: $searchText)
                    .textFieldStyle(.roundedBorder)

                List(filteredApps, selection: $selectedAppId) { app in
                    HStack(spacing: 10) {
                        if let icon = app.icon {
                            Image(nsImage: icon)
                                .resizable()
                                .frame(width: 22, height: 22)
                                .cornerRadius(5)
                        }
                        VStack(alignment: .leading, spacing: 2) {
                            Text(app.name)
                            Text(app.bundleId)
                                .font(.caption)
                                .foregroundStyle(.secondary)
                        }
                    }
                    .padding(.vertical, 4)
                    .tag(app.id)
                }
                .frame(minHeight: 180, maxHeight: 240)

                GroupBox {
                    HStack(spacing: 12) {
                        if let icon = selectedApp?.icon {
                            Image(nsImage: icon)
                                .resizable()
                                .frame(width: 30, height: 30)
                                .cornerRadius(6)
                        }
                        VStack(alignment: .leading, spacing: 2) {
                            Text(appName.isEmpty ? "No app selected" : appName)
                                .font(.headline)
                            Text(bundleId.isEmpty ? "Select an app to continue" : bundleId)
                                .font(.caption)
                                .foregroundStyle(.secondary)
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                } label: {
                    Text("Selected App")
                }

                GroupBox {
                    VStack(alignment: .leading, spacing: 10) {
                        KeybindRow(title: "Focus", binding: $bindings.focus)
                        KeybindRow(title: "Double Blink", binding: $bindings.doubleBlink)
                        KeybindRow(title: "Triple Blink", binding: $bindings.tripleBlink)
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                } label: {
                    Text("Keybinds")
                }
            }
            .frame(minWidth: 680, idealWidth: 720, minHeight: 460)

            HStack {
                Button("Cancel") { isPresented = false }
                Spacer()
                Button(initial == nil ? "Add" : "Save") {
                    let item = AppOverride(
                        id: initial?.id ?? UUID(),
                        appName: appName.isEmpty ? "Unnamed App" : appName,
                        bundleId: bundleId.trimmingCharacters(in: .whitespacesAndNewlines),
                        bindings: bindings
                    )
                    state.upsertOverride(item)
                    isPresented = false
                }
                .buttonStyle(.borderedProminent)
                .disabled(bundleId.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
            }
        }
        .padding(18)
        .onAppear {
            if let initial = initial {
                appName = initial.appName
                bundleId = initial.bundleId
                bindings = initial.bindings
                selectedAppId = initial.bundleId
                selectedAppCache = AppInfo(
                    id: initial.bundleId,
                    name: initial.appName,
                    bundleId: initial.bundleId,
                    icon: NSWorkspace.shared.urlForApplication(withBundleIdentifier: initial.bundleId)
                        .map { NSWorkspace.shared.icon(forFile: $0.path) }
                )
            }
        }
        .onChange(of: selectedAppId) { _, appId in
            guard let appId = appId,
                  let app = catalog.apps.first(where: { $0.id == appId }) else { return }
            appName = app.name
            bundleId = app.bundleId
            selectedAppCache = app
        }
    }

    private var filteredApps: [AppInfo] {
        if searchText.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            return catalog.apps
        }
        return catalog.apps.filter {
            $0.name.localizedCaseInsensitiveContains(searchText)
            || $0.bundleId.localizedCaseInsensitiveContains(searchText)
        }
    }

    private var selectedApp: AppInfo? {
        if let cached = selectedAppCache { return cached }
        guard let appId = selectedAppId else { return nil }
        return catalog.apps.first(where: { $0.id == appId })
    }
}

#Preview {
    OverrideEditorView(
        state: AppState(),
        initial: nil,
        isPresented: .constant(true)
    )
}
