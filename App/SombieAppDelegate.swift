import UIKit
import SwiftUI

final class SombieAppDelegate: UIResponder, UIApplicationDelegate {
    var window: UIWindow?

    func application(_ application: UIApplication, didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]? = nil) -> Bool {
        let win = UIWindow(frame: UIScreen.main.bounds)
        win.rootViewController = UIHostingController(rootView: ContentView())
        window = win
        win.makeKeyAndVisible()
        return true
    }

    func applicationSupportsIndirectInputEvents(_ application: UIApplication) -> Bool { true }
}
