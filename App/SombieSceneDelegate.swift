import UIKit
import SwiftUI

@objc(SombieSceneDelegate)
final class SombieSceneDelegate: UIResponder, UIWindowSceneDelegate {
    var window: UIWindow?

    func scene(_ scene: UIScene, willConnectTo session: UISceneSession, options connectionOptions: UIScene.ConnectionOptions) {
        guard let windowScene = scene as? UIWindowScene else { return }
        let win = UIWindow(windowScene: windowScene)
        win.rootViewController = UIHostingController(rootView: ContentView())
        window = win
        if let app = UIApplication.shared.delegate as? SombieAppDelegate {
            app.window = win
        }
        win.makeKeyAndVisible()
    }
}
