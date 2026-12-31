import SwiftUI
import UniformTypeIdentifiers
import UIKit

struct ContentView: View {
    @StateObject private var model = LauncherModel()
    @State private var showImporter = false

    var body: some View {
        ZStack {
            Color(red: 0.07, green: 0.08, blue: 0.07).ignoresSafeArea()
            ScrollView {
                VStack(alignment: .leading, spacing: 16) {
                    header
                    statusCard
                    actionsCard
                    if !model.message.isEmpty {
                        Text(model.message)
                            .font(.footnote)
                            .foregroundStyle(.secondary)
                    }
                    logCard
                }
                .padding(20)
                .frame(maxWidth: 680, alignment: .leading)
            }
        }
        .preferredColorScheme(.dark)
        .fileImporter(isPresented: $showImporter, allowedContentTypes: [.item], allowsMultipleSelection: false) { result in
            switch result {
            case .success(let urls):
                if let url = urls.first { model.importXAPK(url) }
            case .failure(let error):
                model.alertTitle = "Could not open file"
                model.alertMessage = error.localizedDescription
                model.showAlert = true
            }
        }
        .alert(model.alertTitle, isPresented: $model.showAlert) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(model.alertMessage)
        }
        .sheet(isPresented: $model.showLog) {
            LogSheet(model: model)
        }
    }

    private var header: some View {
        HStack(spacing: 12) {
            Image(systemName: "figure.run")
                .font(.title2.weight(.bold))
                .foregroundStyle(.green)
                .frame(width: 46, height: 46)
                .background(RoundedRectangle(cornerRadius: 12).fill(Color.white.opacity(0.08)))
            VStack(alignment: .leading, spacing: 2) {
                Text("Sombie")
                    .font(.largeTitle.bold())
                Text("iPhone port \(Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "")")
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
            }
        }
    }

    private var statusCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Game files")
                .font(.headline)
            if model.imported {
                Label("Sombie \(model.version) imported", systemImage: "checkmark.circle.fill")
                    .foregroundStyle(.green)
            } else {
                Label("No game imported yet", systemImage: "exclamationmark.circle")
                    .foregroundStyle(.orange)
            }
            Text("Import the free Sombie XAPK from Files. The game files stay on this device and are not in the app.")
                .font(.footnote)
                .foregroundStyle(.secondary)
            if model.busy {
                VStack(alignment: .leading, spacing: 6) {
                    ProgressView(value: model.progress)
                    Text(model.stage).font(.caption).foregroundStyle(.secondary)
                }
            }
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: 16).fill(Color.white.opacity(0.06)))
    }

    private var actionsCard: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack(spacing: 12) {
                Button {
                    showImporter = true
                } label: {
                    Label(model.imported ? "Import New XAPK" : "Import XAPK", systemImage: "square.and.arrow.down")
                        .frame(maxWidth: .infinity)
                }
                .buttonStyle(.bordered)
                .disabled(model.busy || model.gameRunning)

                Button {
                    model.startGame()
                } label: {
                    Label(model.gameRunning ? "Running..." : "Start Sombie", systemImage: "play.fill")
                        .frame(maxWidth: .infinity)
                }
                .buttonStyle(.borderedProminent)
                .disabled(!model.imported || model.busy || model.gameRunning)
            }
            VStack(alignment: .leading, spacing: 6) {
                Text("Graphics scale")
                    .font(.subheadline)
                Picker("Graphics scale", selection: Binding(
                    get: { model.renderScale },
                    set: { model.setRenderScale($0) }
                )) {
                    Text("Fast").tag(0.6)
                    Text("Balanced").tag(0.75)
                    Text("High").tag(1.0)
                }
                .pickerStyle(.segmented)
                Text("Lower is faster and uses less battery. Takes effect the next time the game starts.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }
            VStack(alignment: .leading, spacing: 6) {
                Text("Frame rate")
                    .font(.subheadline)
                Picker("Frame rate", selection: Binding(
                    get: { model.frameRate },
                    set: { model.setFrameRate($0) }
                )) {
                    Text("60 fps").tag(60.0)
                    Text("120 fps").tag(120.0)
                }
                .pickerStyle(.segmented)
                Text("60 fps is Sombie's target and gives steadier frames. 120 fps can drop frames in heavy scenes. Takes effect the next time the game starts.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }
            Text("The game needs StikDebug enabled in the Sombie app (debugger attached for executable memory).")
                .font(.caption)
                .foregroundStyle(.secondary)
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: 16).fill(Color.white.opacity(0.06)))
    }

    private var logCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text("Log").font(.headline)
                Spacer()
                Button("Refresh") { model.refreshLog() }.buttonStyle(.bordered)
                Button("Open") { model.refreshLog(); model.showLog = true }.buttonStyle(.bordered)
            }
            Text(tailPreview(model.logText))
                .font(.system(.caption, design: .monospaced))
                .foregroundStyle(.secondary)
                .frame(maxWidth: .infinity, alignment: .leading)
        }
        .padding(16)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: 16).fill(Color.white.opacity(0.06)))
    }

    private func tailPreview(_ text: String) -> String {
        let lines = text.split(separator: "\n", omittingEmptySubsequences: false)
        return lines.suffix(12).joined(separator: "\n")
    }
}

struct LogSheet: View {
    @ObservedObject var model: LauncherModel
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            ScrollView {
                Text(model.logText)
                    .font(.system(.caption, design: .monospaced))
                    .textSelection(.enabled)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding()
            }
            .background(Color.black)
            .navigationTitle("Log")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Done") { dismiss() }
                }
                ToolbarItem(placement: .primaryAction) {
                    Button("Refresh") { model.refreshLog() }
                }
                ToolbarItem(placement: .primaryAction) {
                    ShareLink(item: model.logText) {
                        Image(systemName: "square.and.arrow.up")
                    }
                }
            }
        }
        .onAppear { model.refreshLog() }
    }
}
