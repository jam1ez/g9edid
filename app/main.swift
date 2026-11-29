// G9 Display: menu bar status and controls for the G9 5120x1440 EDID override and g9daemon.
import SwiftUI
import AppKit
import ServiceManagement

let home = FileManager.default.homeDirectoryForCurrentUser.path
let projectDir = "\(home)/Projects/g9edid"
let edidPath = "\(projectDir)/g9-5120x1440-RB-60Hz.bin"
let disabledPath = "\(projectDir)/DISABLED"
let logPath = "\(home)/Library/Logs/g9daemon.log"
let agentLabel = "local.g9edid.daemon"

struct LogEvent: Identifiable {
    let id = UUID()
    let date: Date
    let text: String
}

struct DaemonInfo {
    var pid: Int? = nil
    var runs: Int? = nil
    var loaded = false
}

@MainActor
final class Model: ObservableObject {
    @Published var status = G9Status()
    @Published var daemon = DaemonInfo()
    @Published var paused = false
    @Published var events: [LogEvent] = []
    @Published var reappliesToday = 0
    @Published var modeSwitchesToday = 0
    @Published var daemonStarted: Date? = nil
    @Published var lastReapply: Date? = nil
    @Published var message: String? = nil
    @Published var openAtLogin = SMAppService.mainApp.status == .enabled
    private var timer: Timer?

    init() {
        refresh()
        timer = Timer.scheduledTimer(withTimeInterval: 3, repeats: true) { [weak self] _ in
            Task { @MainActor in self?.refresh() }
        }
    }

    var healthy: Bool { status.connected != 0 && status.overrideActive != 0 && status.atNative != 0 }

    func refresh() {
        var s = G9Status()
        g9_status(&s)
        status = s
        paused = FileManager.default.fileExists(atPath: disabledPath)
        daemon = Self.readDaemon()
        readLog()
        openAtLogin = SMAppService.mainApp.status == .enabled
    }

    static func readDaemon() -> DaemonInfo {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/bin/launchctl")
        p.arguments = ["print", "gui/\(getuid())/\(agentLabel)"]
        let pipe = Pipe(); p.standardOutput = pipe; p.standardError = Pipe()
        do { try p.run() } catch { return DaemonInfo() }
        let data = pipe.fileHandleForReading.readDataToEndOfFile()
        p.waitUntilExit()
        guard p.terminationStatus == 0, let out = String(data: data, encoding: .utf8) else { return DaemonInfo() }
        var info = DaemonInfo(); info.loaded = true
        for line in out.split(separator: "\n") {
            let t = line.trimmingCharacters(in: .whitespaces)
            if t.hasPrefix("pid = ") { info.pid = Int(t.dropFirst(6)) }
            if t.hasPrefix("runs = ") { info.runs = Int(t.dropFirst(7)) }
        }
        return info
    }

    func readLog() {
        guard let text = try? String(contentsOfFile: logPath, encoding: .utf8) else { events = []; return }
        let fmt = DateFormatter(); fmt.dateFormat = "yyyy-MM-dd HH:mm:ss"
        var parsed: [LogEvent] = []
        for line in text.split(separator: "\n") where line.count > 20 {
            let ts = String(line.prefix(19))
            guard let d = fmt.date(from: ts) else { continue }
            parsed.append(LogEvent(date: d, text: String(line.dropFirst(20))))
        }
        let cal = Calendar.current
        reappliesToday = parsed.filter { cal.isDateInToday($0.date) && $0.text.hasPrefix("override missing") }.count
        modeSwitchesToday = parsed.filter { cal.isDateInToday($0.date) && $0.text.hasPrefix("switched") }.count
        daemonStarted = parsed.last(where: { $0.text.hasPrefix("g9daemon started") })?.date
        lastReapply = parsed.last(where: { $0.text.hasPrefix("override missing") })?.date
        events = Array(parsed.suffix(6).reversed())
    }

    func setNative() { report(g9_set_mode(5120, 1440, 60), ok: "Switched to 5120 × 1440 @ 60 Hz") }
    func setFallback() { report(g9_set_mode(3840, 1080, 120), ok: "Switched to 3840 × 1080 @ 120 Hz") }
    func reapply() {
        report(g9_apply_override(edidPath), ok: "Override applied. The G9 reconnects in a few seconds.")
    }
    func removeOverride() {
        if !paused { togglePause() }
        report(g9_remove_override(), ok: "Override removed and auto-keep paused.")
    }

    func togglePause() {
        let fm = FileManager.default
        if paused { try? fm.removeItem(atPath: disabledPath) }
        else { fm.createFile(atPath: disabledPath, contents: nil) }
        refresh()
    }

    func restartDaemon() {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/bin/launchctl")
        p.arguments = ["kickstart", "-k", "gui/\(getuid())/\(agentLabel)"]
        try? p.run(); p.waitUntilExit()
        message = p.terminationStatus == 0 ? "Daemon restarted." : "Couldn't restart the daemon (launchctl \(p.terminationStatus))."
        DispatchQueue.main.asyncAfter(deadline: .now() + 1) { self.refresh() }
    }

    func setOpenAtLogin(_ on: Bool) {
        do {
            if on { try SMAppService.mainApp.register() } else { try SMAppService.mainApp.unregister() }
        } catch { message = "Open at login: \(error.localizedDescription)" }
        openAtLogin = SMAppService.mainApp.status == .enabled
    }

    private func report(_ code: Int32, ok: String) {
        switch code {
        case 0: message = ok
        case -1: message = "That mode isn't available. Is the override on?"
        case -3: message = "G9 not found."
        default: message = "Failed (code \(code))."
        }
        DispatchQueue.main.asyncAfter(deadline: .now() + 1) { self.refresh() }
        DispatchQueue.main.asyncAfter(deadline: .now() + 8) { self.refresh() }
    }
}

struct Row: View {
    let label: String
    let value: String
    var tint: Color? = nil
    var body: some View {
        HStack(alignment: .firstTextBaseline) {
            Text(label).foregroundStyle(.secondary)
            Spacer(minLength: 12)
            Text(value).foregroundStyle(tint ?? .primary).multilineTextAlignment(.trailing)
        }
        .font(.callout)
    }
}

struct Section<Content: View>: View {
    let title: String
    @ViewBuilder var content: Content
    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(title).font(.caption.weight(.semibold)).foregroundStyle(.secondary)
            VStack(alignment: .leading, spacing: 6) { content }
                .padding(10)
                .frame(maxWidth: .infinity, alignment: .leading)
                .background(RoundedRectangle(cornerRadius: 6).fill(Color.primary.opacity(0.05)))
        }
    }
}

struct PanelView: View {
    @ObservedObject var model: Model
    let rel = RelativeDateTimeFormatter()

    func ago(_ d: Date?) -> String { d.map { rel.localizedString(for: $0, relativeTo: Date()) } ?? "never" }

    var statusLine: (String, Color) {
        let s = model.status
        if s.connected == 0 { return ("G9 not connected", .secondary) }
        if s.overrideActive == 0 { return ("Override missing", .red) }
        if s.atNative == 0 { return ("Override on, other resolution", .orange) }
        return ("Native 5120 × 1440", .green)
    }

    // Link encoding values seen on this Mac: 2 = RGB (AOC, SDR), 3 = YCbCr 4:2:2 (G9, HDR).
    func signal(_ s: G9Status) -> String {
        guard s.linkValid != 0 else { return "—" }
        let enc: String
        switch s.linkEncoding {
        case 2: enc = "RGB"
        case 3: enc = "YCbCr 4:2:2"
        default: enc = "encoding \(s.linkEncoding)"
        }
        var parts = ["\(s.linkDepth)-bit \(enc)"]
        switch s.linkEOTF {
        case 0: parts.append("SDR")
        case 2: parts.append("PQ")
        default: parts.append("EOTF \(s.linkEOTF)")
        }
        if s.linkColorimetry == 7 { parts.append("BT.2020") }
        return parts.joined(separator: ", ")
    }

    var body: some View {
        let s = model.status
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 8) {
                Circle().fill(statusLine.1).frame(width: 10, height: 10)
                Text("Odyssey G9").font(.headline)
                Spacer()
                Text(statusLine.0).font(.callout).foregroundStyle(statusLine.1)
            }

            Section(title: "Display") {
                VStack(spacing: 6) {
                    Row(label: "Resolution", value: s.displayID == 0 ? "—" :
                        "\(s.width) × \(s.height) @ \(String(format: "%.0f", s.refreshHz)) Hz")
                    Row(label: "EDID override", value: s.connected == 0 ? "—" :
                        (s.overrideActive != 0 ? "Active (\(s.edidBytes) bytes read)" : "Missing"),
                        tint: s.connected != 0 && s.overrideActive == 0 ? .red : nil)
                    Row(label: "5120 × 1440 mode", value: s.nativeModeAvailable != 0 ? "Available" : "Not listed")
                    Row(label: "Timing", value: "CVT-RB, 469.00 MHz of 594 MHz")
                    Row(label: "HDR", value: s.displayID == 0 ? "—" :
                        (s.hdrEnabled != 0 ? "On" : (s.hdrSupported != 0 ? "Off (supported)" : "Not supported")))
                    Row(label: "Signal", value: signal(s))
                }
            }

            Section(title: "Auto-keep daemon") {
                VStack(spacing: 6) {
                    Row(label: "Auto-keep", value: !model.daemon.loaded ? "Not installed" :
                        (model.paused ? "Paused" : (model.daemon.pid != nil ? "Running (pid \(model.daemon.pid!))" : "Stopped")),
                        tint: model.daemon.pid == nil || model.paused ? .orange : nil)
                    Row(label: "Started", value: ago(model.daemonStarted))
                    Row(label: "Last reapply", value: ago(model.lastReapply))
                    Row(label: "Today", value: "\(model.reappliesToday) reapply\(model.reappliesToday == 1 ? "" : "s"), \(model.modeSwitchesToday) mode switch\(model.modeSwitchesToday == 1 ? "" : "es")")
                    if let runs = model.daemon.runs { Row(label: "Launches this login", value: "\(runs)") }
                }
            }

            if !model.events.isEmpty {
                Section(title: "Recent events") {
                    VStack(alignment: .leading, spacing: 3) {
                        ForEach(model.events) { e in
                            HStack(alignment: .firstTextBaseline, spacing: 8) {
                                Text(e.date, style: .time).monospacedDigit().foregroundStyle(.secondary)
                                Text(e.text).lineLimit(1).truncationMode(.tail)
                            }
                            .font(.caption)
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }
            }

            VStack(spacing: 6) {
                HStack {
                    Button("5120 × 1440 @ 60") { model.setNative() }
                        .disabled(s.nativeModeAvailable == 0 || s.atNative != 0)
                    Button("3840 × 1080 @ 120") { model.setFallback() }
                        .disabled(s.displayID == 0)
                }
                HStack {
                    Button("Reapply override") { model.reapply() }.disabled(s.connected == 0)
                    Button(model.paused ? "Resume auto-keep" : "Pause auto-keep") { model.togglePause() }
                }
                HStack {
                    Button("Remove override") { model.removeOverride() }.disabled(s.connected == 0 || s.overrideActive == 0)
                    Button("Restart daemon") { model.restartDaemon() }.disabled(!model.daemon.loaded)
                }
            }
            .controlSize(.small)
            .frame(maxWidth: .infinity)

            if let m = model.message {
                Text(m).font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }

            Divider()
            HStack {
                Toggle("Open at login", isOn: Binding(get: { model.openAtLogin }, set: { model.setOpenAtLogin($0) }))
                    .toggleStyle(.checkbox).font(.callout)
                Spacer()
                Button("Log") { NSWorkspace.shared.open(URL(fileURLWithPath: logPath)) }
                Button("Quit") { NSApp.terminate(nil) }
            }
            .controlSize(.small)
        }
        .padding(14)
        .frame(width: 360)
        .onAppear { model.refresh() }
    }
}

@main
struct G9DisplayApp: App {
    @StateObject private var model = Model()

    init() {
        // Debug: `G9Display --snapshot out.png` renders the panel to a PNG and exits.
        let args = CommandLine.arguments
        if let i = args.firstIndex(of: "--snapshot"), i + 1 < args.count {
            MainActor.assumeIsolated {
                let m = Model()
                let r = ImageRenderer(content: PanelView(model: m).background(Color(nsColor: .windowBackgroundColor)))
                r.scale = 2
                if let img = r.nsImage, let tiff = img.tiffRepresentation,
                   let rep = NSBitmapImageRep(data: tiff), let png = rep.representation(using: .png, properties: [:]) {
                    try? png.write(to: URL(fileURLWithPath: args[i + 1]))
                }
            }
            exit(0)
        }
        // Setup: `G9Display --register-login` adds the app to Login Items and exits.
        if args.contains("--register-login") {
            do { try SMAppService.mainApp.register(); print("registered: \(SMAppService.mainApp.status.rawValue)") }
            catch { print("register failed: \(error)") }
            exit(0)
        }
    }
    var body: some Scene {
        MenuBarExtra {
            PanelView(model: model)
        } label: {
            Image(systemName: model.healthy || model.status.connected == 0 ? "display" : "display.trianglebadge.exclamationmark")
        }
        .menuBarExtraStyle(.window)
    }
}
