import Foundation
import UIKit

final class LauncherModel: ObservableObject {
    @Published var imported = false
    @Published var version = ""
    @Published var busy = false
    @Published var progress = 0.0
    @Published var stage = ""
    @Published var gameRunning = false
    @Published var message = ""
    @Published var logText = ""
    @Published var showLog = false
    @Published var alertTitle = ""
    @Published var alertMessage = ""
    @Published var showAlert = false
    @Published var renderScale = 0.75
    @Published var frameRate = 60.0

    let fm = FileManager.default

    var rootURL: URL {
        let base = fm.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        return base.appendingPathComponent("Sombie", isDirectory: true)
    }
    var gameURL: URL { rootURL.appendingPathComponent("game", isDirectory: true) }
    var libURL: URL { rootURL.appendingPathComponent("lib", isDirectory: true) }
    var docsURL: URL {
        let base = fm.urls(for: .documentDirectory, in: .userDomainMask)[0]
        return base.appendingPathComponent("Sombie", isDirectory: true)
    }
    var logURL: URL { docsURL.appendingPathComponent("sombie-loader.log") }

    init() {
        try? fm.createDirectory(at: rootURL, withIntermediateDirectories: true)
        try? fm.createDirectory(at: docsURL, withIntermediateDirectories: true)
        logURL.path.withCString { sombie_set_log_path($0) }
        if let saved = UserDefaults.standard.object(forKey: "renderScale") as? Double, saved > 0 {
            renderScale = saved
        }
        if let saved = UserDefaults.standard.object(forKey: "frameRate") as? Double, saved > 0 {
            frameRate = saved
        }
        sombie_set_render_scale(Float(renderScale))
        sombie_set_monitor_hz(Int32(frameRate))
        refreshState()
        refreshLog()
    }

    func refreshState() {
        let rootPath = rootURL.path
        var buf = [CChar](repeating: 0, count: 128)
        let ok: Int32 = rootPath.withCString { rp in
            buf.withUnsafeMutableBufferPointer { bp in
                sombie_game_imported(rp, bp.baseAddress, bp.count)
            }
        }
        imported = ok != 0
        if imported {
            version = String(cString: buf)
        } else {
            version = ""
        }
    }

    func refreshLog() {
        var parts: [String] = []
        let files = [
            logURL,
            gameURL.appendingPathComponent("sombie-debug.log"),
            gameURL.appendingPathComponent("sombie-debug.prev.log"),
        ]
        for url in files {
            if let text = tailOfFile(url, maxBytes: 160_000), !text.isEmpty {
                parts.append("===== \(url.lastPathComponent) =====\n" + text)
            }
        }
        logText = parts.isEmpty ? "No log yet." : parts.joined(separator: "\n\n")
    }

    private func tailOfFile(_ url: URL, maxBytes: Int) -> String? {
        guard let handle = try? FileHandle(forReadingFrom: url) else { return nil }
        defer { try? handle.close() }
        let size = (try? handle.seekToEnd()) ?? 0
        if size > UInt64(maxBytes) {
            try? handle.seek(toOffset: size - UInt64(maxBytes))
        } else {
            try? handle.seek(toOffset: 0)
        }
        guard let data = try? handle.readToEnd() else { return nil }
        return String(decoding: data, as: UTF8.self)
    }

    func importXAPK(_ url: URL) {
        guard !busy else { return }
        busy = true
        progress = 0
        stage = "Opening XAPK..."
        message = ""
        let root = rootURL.path
        let logPath = logURL.path
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            guard let self = self else { return }
            let started = url.startAccessingSecurityScopedResource()
            defer { if started { url.stopAccessingSecurityScopedResource() } }
            var errBuf = [CChar](repeating: 0, count: 1024)
            let ctx = Unmanaged.passUnretained(self).toOpaque()
            let rc: Int32 = url.path.withCString { xapkPath in
                root.withCString { rootPath in
                    logPath.withCString { lp in
                        sombie_set_log_path(lp)
                        return errBuf.withUnsafeMutableBufferPointer { eb in
                            sombie_import_xapk(xapkPath, rootPath, importProgressCallback, ctx, eb.baseAddress, eb.count)
                        }
                    }
                }
            }
            let errText = String(cString: errBuf)
            DispatchQueue.main.async {
                self.busy = false
                if rc == 0 {
                    self.progress = 1.0
                    self.stage = "Import complete"
                    self.message = "XAPK imported."
                } else {
                    self.stage = "Import failed"
                    self.message = errText.isEmpty ? "Unknown import error" : errText
                    self.alertTitle = "Import failed"
                    self.alertMessage = self.message
                    self.showAlert = true
                }
                self.refreshState()
                self.refreshLog()
            }
        }
    }

    func setRenderScale(_ value: Double) {
        renderScale = value
        UserDefaults.standard.set(value, forKey: "renderScale")
        sombie_set_render_scale(Float(value))
    }

    func setFrameRate(_ value: Double) {
        frameRate = value
        UserDefaults.standard.set(value, forKey: "frameRate")
        sombie_set_monitor_hz(Int32(value))
    }

    func startGame() {
        guard imported, !gameRunning else { return }
        sombie_set_render_scale(Float(renderScale))
        sombie_set_monitor_hz(Int32(frameRate))
        var probeMsg = [CChar](repeating: 0, count: 512)
        let probeOK: Int32 = probeMsg.withUnsafeMutableBufferPointer { bp in
            sombie_exec_probe(bp.baseAddress, bp.count)
        }
        let probeText = String(cString: probeMsg)
        if probeOK == 0 {
            alertTitle = "StikDebug needed"
            alertMessage = "The game code needs executable memory. \(probeText).\n\nTurn StikDebug on with the debugger attached to Sombie. On iOS 26+ (A15/M2 or newer), also select universal.js as the JIT launch Script in LiveContainer or StikDebug, then try again."
            showAlert = true
            return
        }
        gameRunning = true
        stage = "Starting game..."
        message = ""
        refreshLog()
        let root = rootURL.path
        let gamePath = gameURL.path
        let logPath = logURL.path
        RunLoop.main.perform { [weak self] in
            guard let self = self else { return }
            var errBuf = [CChar](repeating: 0, count: 1024)
            let rc: Int32 = root.withCString { rp in
                gamePath.withCString { gp in
                    logPath.withCString { lp in
                        errBuf.withUnsafeMutableBufferPointer { eb in
                            sombie_run_game(rp, gp, lp, eb.baseAddress, eb.count)
                        }
                    }
                }
            }
            self.gameRunning = false
            self.refreshLog()
            if rc != 0 {
                let errText = String(cString: errBuf)
                self.alertTitle = "Game did not start"
                self.alertMessage = errText.isEmpty ? "The game exited with code \(rc). See the log for details." : errText
                self.showAlert = true
            }
            self.refreshState()
            (UIApplication.shared.delegate as? SombieAppDelegate)?.window?.makeKeyAndVisible()
        }
    }
}

func importProgressCallback(_ ctx: UnsafeMutableRawPointer?, _ stagePtr: UnsafePointer<CChar>?, _ frac: Double) {
    guard let ctx = ctx, let stagePtr = stagePtr else { return }
    let model = Unmanaged<LauncherModel>.fromOpaque(ctx).takeUnretainedValue()
    let text = String(cString: stagePtr)
    DispatchQueue.main.async {
        model.stage = text
        model.progress = frac
    }
}
