//
//  ContentView.swift
//  thought
//
//  Created by Montek Kundan on 2026-01-30.
//

import SwiftUI

struct ContentView: View {
    @StateObject private var state = AppState()
    @StateObject private var serial = SerialManager()
    @StateObject private var toasts = ToastCenter()
    @State private var showEditor = false
    @State private var editingOverride: AppOverride? = nil
    @State private var currentBeta: Double = 0
    @State private var currentFocusThreshold: Double = 0
    @State private var currentBlinkLow: Double = 0
    @State private var currentBlinkHigh: Double = 0
    @State private var focusDetected: Bool = false
    @State private var arduinoDetectionEnabled: Bool = false
    @State private var calibrationStatus: String = "Idle"
    @State private var calibrationLines: [String] = []
    @State private var signalQualityScore: Int = 0
    @State private var signalQualityStatus: String = "unknown"
    @State private var signalClipPct: Double = 0
    @State private var signalEEGSpan: Double = 0
    @State private var signalEOGSpan: Double = 0
    @State private var calibrationQuality: String = "unknown"

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(spacing: 14) {
                    statusCard
                    signalCard
                    calibrationCard
                    controlCard
                    globalBindingsCard
                    overridesCard
                }
                .padding(12)
                .frame(maxWidth: 820)
                .frame(maxWidth: .infinity)
            }
            .navigationTitle("Thought Controls")
            .toolbar {
                ToolbarItem(placement: .primaryAction) {
                    Button {
                        editingOverride = nil
                        showEditor = true
                    } label: {
                        Label("Add App Override", systemImage: "plus")
                    }
                }
            }
        }
        .sheet(isPresented: $showEditor) {
            OverrideEditorView(
                state: state,
                initial: editingOverride,
                isPresented: $showEditor
            )
        }
        .controlSize(.small)
        .font(.callout)
        .overlay(alignment: .bottomTrailing) {
            VStack(alignment: .trailing, spacing: 8) {
                ForEach(toasts.toasts) { toast in
                    VStack(alignment: .leading, spacing: 4) {
                        Text(toast.title)
                            .font(.headline)
                        if let subtitle = toast.subtitle {
                            Text(subtitle)
                                .font(.caption)
                                .foregroundStyle(.secondary)
                        }
                    }
                    .padding(10)
                    .background(.ultraThinMaterial, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                }
            }
            .padding(12)
        }
        .onAppear {
            serial.onLine = handleSerialLine(_:)
        }
        .onChange(of: state.activeBundleId) { _, _ in
            syncBindingsIfConnected()
        }
        .onChange(of: state.globalBindings) { _, _ in
            syncBindingsIfConnected()
        }
        .onChange(of: state.overrides) { _, _ in
            syncBindingsIfConnected()
        }
        .onDisappear {
            if serial.isConnected {
                serial.send("enable off")
                serial.disconnect()
            }
        }
    }

    private var statusCard: some View {
        GroupBox {
            VStack(alignment: .leading, spacing: 10) {
                HStack(alignment: .top, spacing: 16) {
                    VStack(alignment: .leading, spacing: 6) {
                        Text("Status")
                            .font(.headline)
                        Text(state.activeProfileDescription)
                            .font(.subheadline)
                            .foregroundStyle(.secondary)
                    }
                    Spacer()
                    Toggle(isOn: detectionBinding) {
                        Text("Detection")
                            .font(.headline)
                    }
                    .toggleStyle(.switch)
                    .labelsHidden()
                }
                Divider()
                HStack(spacing: 8) {
                    Picker("Serial", selection: $serial.selectedPort) {
                        ForEach(serial.ports, id: \.self) { port in
                            Text(port).tag(Optional(port))
                        }
                    }
                    .frame(maxWidth: 260)
                    Button(serial.isConnected ? "Disconnect" : "Connect") {
                        if serial.isConnected {
                            serial.send("enable off")
                            serial.disconnect()
                        } else {
                            serial.connect()
                            DispatchQueue.main.asyncAfter(deadline: .now() + 1.2) {
                                syncBindingsIfConnected()
                                serial.send("set telemetry=on")
                                serial.send("enable \(state.detectionEnabled ? "on" : "off")")
                                serial.send("get config")
                            }
                        }
                    }
                    .buttonStyle(.borderedProminent)
                    Button {
                        serial.refreshPorts()
                    } label: {
                        Image(systemName: "arrow.clockwise")
                    }
                    .buttonStyle(.bordered)
                    Text(serial.status)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }
            }
        } label: {
            Label("Runtime", systemImage: "waveform")
        }
    }

    private var signalCard: some View {
        GroupBox {
            VStack(alignment: .leading, spacing: 10) {
                HStack {
                    Text("Live Focus")
                        .font(.headline)
                    Spacer()
                    Text(focusBadgeText)
                        .font(.caption)
                        .padding(.horizontal, 8)
                        .padding(.vertical, 3)
                        .background(focusBadgeColor.opacity(0.2))
                        .clipShape(Capsule())
                }

                HStack(spacing: 8) {
                    Text("Beta")
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                    Text(String(format: "%.2f", currentBeta))
                        .monospacedDigit()
                    Spacer()
                    Text("Threshold")
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                    Text(String(format: "%.2f", currentFocusThreshold))
                        .monospacedDigit()
                }
                HStack(spacing: 8) {
                    Text("Blink Window")
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                    Text(String(format: "%.2f - %.2f", currentBlinkLow, currentBlinkHigh))
                        .monospacedDigit()
                }

                HStack(spacing: 8) {
                    Text("Signal Quality")
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                    Text("\(signalQualityScore)")
                        .monospacedDigit()
                    Text(signalQualityStatus.uppercased())
                        .font(.caption2)
                        .padding(.horizontal, 6)
                        .padding(.vertical, 2)
                        .background(signalQualityColor.opacity(0.2))
                        .clipShape(Capsule())
                    Spacer()
                    Text(String(format: "clip %.2f%% | eeg span %.2f | eog span %.2f", signalClipPct, signalEEGSpan, signalEOGSpan))
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }

                ProgressView(value: clampedFocusProgress, total: focusProgressTotal)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        } label: {
            Label("Signal", systemImage: "chart.xyaxis.line")
        }
    }

    private var calibrationCard: some View {
        GroupBox {
            VStack(alignment: .leading, spacing: 10) {
                HStack {
                    Text("Calibration")
                        .font(.headline)
                    Spacer()
                    Button("Start Calibration") {
                        guard serial.isConnected else { return }
                        calibrationStatus = "Running..."
                        calibrationLines.removeAll(keepingCapacity: true)
                        serial.send("c")
                    }
                    .buttonStyle(.borderedProminent)
                    .disabled(!serial.isConnected)
                }
                Text(calibrationStatus)
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
                HStack(spacing: 8) {
                    Text("Calibration quality")
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                    Text(calibrationQuality.uppercased())
                        .font(.caption2)
                        .padding(.horizontal, 6)
                        .padding(.vertical, 2)
                        .background(calibrationQualityColor.opacity(0.2))
                        .clipShape(Capsule())
                }
                if !calibrationLines.isEmpty {
                    ForEach(calibrationLines.indices, id: \.self) { idx in
                        Text(calibrationLines[idx])
                            .font(.caption)
                            .foregroundStyle(.secondary)
                            .lineLimit(1)
                    }
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        } label: {
            Label("Calibration", systemImage: "dot.scope")
        }
    }

    private var controlCard: some View {
        GroupBox {
            VStack(alignment: .leading, spacing: 12) {
                Text("Test Inputs")
                    .font(.headline)
                Text("Use these to verify keybinds without the Arduino.")
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
                HStack(spacing: 12) {
                    Button("Focus") { trigger(.focus) }
                    Button("Double Blink") { trigger(.doubleBlink) }
                    Button("Triple Blink") { trigger(.tripleBlink) }
                }
                .buttonStyle(.borderedProminent)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        } label: {
            Label("Controls", systemImage: "dot.radiowaves.left.and.right")
        }
    }

    private var globalBindingsCard: some View {
        GroupBox {
            VStack(alignment: .leading, spacing: 16) {
                Text("Global Keybinds")
                    .font(.headline)
                KeybindRow(
                    title: "Focus",
                    binding: bindingFor(action: .focus)
                )
                KeybindRow(
                    title: "Double Blink",
                    binding: bindingFor(action: .doubleBlink)
                )
                KeybindRow(
                    title: "Triple Blink",
                    binding: bindingFor(action: .tripleBlink)
                )
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        } label: {
            Label("Global", systemImage: "globe")
        }
    }

    private var overridesCard: some View {
        GroupBox {
            VStack(alignment: .leading, spacing: 12) {
                Text("Per‑App Overrides")
                    .font(.headline)
                if state.overrides.isEmpty {
                    Text("No overrides yet. Add one to customize keybinds per app.")
                        .foregroundStyle(.secondary)
                } else {
                    ForEach(state.overrides) { overrideItem in
                        OverrideRow(
                            overrideItem: overrideItem,
                            isActive: overrideItem.bundleId == state.activeBundleId
                        ) {
                            editingOverride = overrideItem
                            showEditor = true
                        } onDelete: {
                            state.deleteOverride(overrideItem)
                        }
                    }
                }
                Button {
                    editingOverride = nil
                    showEditor = true
                } label: {
                    Label("Add Override", systemImage: "plus.circle")
                }
                .buttonStyle(.bordered)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        } label: {
            Label("Overrides", systemImage: "app.badge")
        }
    }

    private func trigger(_ action: ActionType) {
        if serial.isConnected {
            switch action {
            case .focus:
                serial.send("trigger focus")
            case .doubleBlink:
                serial.send("trigger double")
            case .tripleBlink:
                serial.send("trigger triple")
            }
        } else {
            state.trigger(action)
        }
    }

    private func syncBindingsIfConnected() {
        guard serial.isConnected else { return }
        let bindings = state.resolvedBindings()

        serial.send("set focus_output=\(bindings.focus.mode == .text ? "text" : "key")")
        serial.send("set double_output=\(bindings.doubleBlink.mode == .text ? "text" : "key")")
        serial.send("set triple_output=\(bindings.tripleBlink.mode == .text ? "text" : "key")")

        serial.send("set focus_text=\(bindings.focus.text)")
        serial.send("set double_text=\(bindings.doubleBlink.text)")
        serial.send("set triple_text=\(bindings.tripleBlink.text)")

        serial.send("set focus_key=\(bindings.focus.key)")
        serial.send("set double_key=\(bindings.doubleBlink.key)")
        serial.send("set triple_key=\(bindings.tripleBlink.key)")
        serial.send("set focus_mods=\(bindings.focus.modifiers.joined(separator: "+"))")
        serial.send("set double_mods=\(bindings.doubleBlink.modifiers.joined(separator: "+"))")
        serial.send("set triple_mods=\(bindings.tripleBlink.modifiers.joined(separator: "+"))")
        serial.send("set focus_mode=tap")
    }

    private func handleSerialLine(_ line: String) {
        if line.hasPrefix("[telemetry] beta=") {
            if let beta = extractNumericValue(prefix: "[telemetry] beta=", from: line) {
                currentBeta = beta
            }
        }

        if line.hasPrefix("[config] beta=") {
            if let betaThreshold = extractNumericValue(prefix: "[config] beta=", from: line) {
                currentFocusThreshold = betaThreshold
            }
        }
        if line.hasPrefix("[config] detection=") {
            arduinoDetectionEnabled = line.contains("on")
            if !arduinoDetectionEnabled {
                focusDetected = false
            }
        }
        if line.hasPrefix("[config] blink_low=") {
            if let blinkLow = extractNumericValue(prefix: "[config] blink_low=", from: line) {
                currentBlinkLow = blinkLow
            }
        }
        if line.hasPrefix("[config] blink_high=") {
            if let blinkHigh = extractNumericValue(prefix: "[config] blink_high=", from: line) {
                currentBlinkHigh = blinkHigh
            }
        }
        if line.hasPrefix("[cal] suggested_beta_threshold~") {
            if let betaThreshold = extractNumericValue(prefix: "[cal] suggested_beta_threshold~", from: line) {
                currentFocusThreshold = betaThreshold
            }
        }
        if line.hasPrefix("[cal] suggested_blink_lower~") {
            if let blinkLow = extractNumericValue(prefix: "[cal] suggested_blink_lower~", from: line) {
                currentBlinkLow = blinkLow
            }
        }
        if line.hasPrefix("[cal] suggested_blink_upper~") {
            if let blinkHigh = extractNumericValue(prefix: "[cal] suggested_blink_upper~", from: line) {
                currentBlinkHigh = blinkHigh
            }
        }
        if line.hasPrefix("[cal] quality=") {
            calibrationQuality = line.replacingOccurrences(of: "[cal] quality=", with: "").trimmingCharacters(in: .whitespaces)
        }

        if line.hasPrefix("[cal]") {
            calibrationStatus = line
            calibrationLines.append(line)
            if calibrationLines.count > 4 {
                calibrationLines.removeFirst(calibrationLines.count - 4)
            }
            if line.contains("complete") {
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) {
                    serial.send("get config")
                }
            }
        }

        if line.contains("[event]") {
            if line.contains("focus_on") {
                focusDetected = true
                toasts.push(.init(title: "Focus Triggered", subtitle: eventSubtitle(action: .focus, rawLine: line)))
            } else if line.contains("focus_off") {
                focusDetected = false
                toasts.push(.init(title: "Focus Triggered", subtitle: eventSubtitle(action: .focus, rawLine: line)))
            } else if line.contains("double_blink") {
                toasts.push(.init(title: "Double Blink", subtitle: eventSubtitle(action: .doubleBlink, rawLine: line)))
            } else if line.contains("triple_blink") {
                toasts.push(.init(title: "Triple Blink", subtitle: eventSubtitle(action: .tripleBlink, rawLine: line)))
            }
        }

        if line.hasPrefix("[enable] on") {
            arduinoDetectionEnabled = true
        } else if line.hasPrefix("[enable] off") {
            arduinoDetectionEnabled = false
            focusDetected = false
        } else if line.hasPrefix("[quality] ") {
            let payload = line.replacingOccurrences(of: "[quality] ", with: "")
            if let score = extractIntField("score", from: payload) {
                signalQualityScore = score
            }
            if let clip = extractDoubleField("clip_pct", from: payload) {
                signalClipPct = clip
            }
            if let eegSpan = extractDoubleField("eeg_span", from: payload) {
                signalEEGSpan = eegSpan
            }
            if let eogSpan = extractDoubleField("eog_span", from: payload) {
                signalEOGSpan = eogSpan
            }
            if let status = extractStringField("status", from: payload) {
                signalQualityStatus = status
            }
        }
    }

    private func extractNumericValue(prefix: String, from line: String) -> Double? {
        guard line.hasPrefix(prefix) else { return nil }
        let raw = line.dropFirst(prefix.count)
        let token = raw.split(separator: " ").first ?? Substring(raw)
        return Double(token)
    }

    private func extractDoubleField(_ name: String, from payload: String) -> Double? {
        guard let token = payload.split(separator: " ").first(where: { $0.hasPrefix("\(name)=") }) else { return nil }
        return Double(token.split(separator: "=").last ?? "")
    }

    private func extractIntField(_ name: String, from payload: String) -> Int? {
        guard let token = payload.split(separator: " ").first(where: { $0.hasPrefix("\(name)=") }) else { return nil }
        return Int(token.split(separator: "=").last ?? "")
    }

    private func extractStringField(_ name: String, from payload: String) -> String? {
        guard let token = payload.split(separator: " ").first(where: { $0.hasPrefix("\(name)=") }) else { return nil }
        return String(token.split(separator: "=").last ?? "")
    }

    private var focusProgressTotal: Double {
        max(currentFocusThreshold, 1)
    }

    private var clampedFocusProgress: Double {
        min(max(currentBeta, 0), focusProgressTotal)
    }

    private var focusEstimate: Bool {
        arduinoDetectionEnabled && currentBeta >= currentFocusThreshold && currentFocusThreshold > 0
    }

    private var focusBadgeText: String {
        if !arduinoDetectionEnabled { return "Detection OFF" }
        if focusDetected { return "Focused" }
        if focusEstimate { return "Above threshold" }
        return "Not focused"
    }

    private var focusBadgeColor: Color {
        if !arduinoDetectionEnabled { return .secondary }
        if focusDetected { return .green }
        if focusEstimate { return .orange }
        return .secondary
    }

    private var signalQualityColor: Color {
        switch signalQualityStatus.lowercased() {
        case "good": return .green
        case "fair": return .orange
        case "poor": return .red
        default: return .secondary
        }
    }

    private var calibrationQualityColor: Color {
        switch calibrationQuality.lowercased() {
        case "good": return .green
        case "poor": return .red
        default: return .secondary
        }
    }

    private func eventSubtitle(action: ActionType, rawLine: String) -> String {
        let binding = state.resolvedBindings().binding(for: action)
        let keyInfo: String
        if binding.mode == .text {
            keyInfo = "text: \"\(binding.text)\""
        } else {
            let key = binding.key.isEmpty ? "(none)" : binding.key
            let mods = binding.modifiers.map { $0.uppercased() }.joined(separator: "+")
            let combo = mods.isEmpty ? key : "\(mods)+\(key)"
            keyInfo = "key: \(combo) (tap)"
        }
        let target = state.activeBundleId ?? "unknown"
        return "\(keyInfo) | app: \(target) | \(rawLine)"
    }

    private var detectionBinding: Binding<Bool> {
        Binding(
            get: { state.detectionEnabled },
            set: { newValue in
                state.detectionEnabled = newValue
                if serial.isConnected {
                    serial.send("enable \(newValue ? "on" : "off")")
                }
            }
        )
    }

    private func bindingFor(action: ActionType) -> Binding<KeyBinding> {
        Binding(
            get: {
                switch action {
                case .focus: return state.globalBindings.focus
                case .doubleBlink: return state.globalBindings.doubleBlink
                case .tripleBlink: return state.globalBindings.tripleBlink
                }
            },
            set: { newBinding in
                var sanitized = newBinding
                sanitized.hold = false
                switch action {
                case .focus:
                    state.globalBindings.focus = sanitized
                case .doubleBlink:
                    state.globalBindings.doubleBlink = sanitized
                case .tripleBlink:
                    state.globalBindings.tripleBlink = sanitized
                }
                syncBindingsIfConnected()
            }
        )
    }
}

#Preview {
    ContentView()
}
