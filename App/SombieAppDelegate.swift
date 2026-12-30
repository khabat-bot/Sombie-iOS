import UIKit
import SwiftUI

final class SombieAppDelegate: UIResponder, UIApplicationDelegate {
    var window: UIWindow?

    func application(_ application: UIApplication, didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]? = nil) -> Bool {
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.2) { [weak self] in
            guard let self = self, self.window == nil else { return }
            self.makeLauncherWindow(scene: SombieAppDelegate.activeWindowScene())
        }
        return true
    }

    static func activeWindowScene() -> UIWindowScene? {
        let scenes = UIApplication.shared.connectedScenes.compactMap { $0 as? UIWindowScene }
        return scenes.first(where: { $0.activationState == .foregroundActive }) ?? scenes.first
    }

    func makeLauncherWindow(scene: UIWindowScene?) {
        let win: UIWindow
        if let scene = scene {
            win = UIWindow(windowScene: scene)
        } else {
            win = UIWindow(frame: UIScreen.main.bounds)
        }
        win.rootViewController = UIHostingController(rootView: ContentView())
        window = win
        win.makeKeyAndVisible()
    }

    func applicationSupportsIndirectInputEvents(_ application: UIApplication) -> Bool { true }

    func application(_ application: UIApplication, supportedInterfaceOrientationsFor window: UIWindow?) -> UIInterfaceOrientationMask {
        return .landscape
    }
}
