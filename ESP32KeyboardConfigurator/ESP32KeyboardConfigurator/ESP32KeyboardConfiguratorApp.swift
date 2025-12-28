//
//  ESP32KeyboardConfiguratorApp.swift
//  ESP32KeyboardConfigurator
//
//  Main application entry point
//

import SwiftUI

@main
struct ESP32KeyboardConfiguratorApp: App {
    var body: some Scene {
        WindowGroup {
            ContentView()
        }
        .windowStyle(.hiddenTitleBar)
        .windowResizability(.contentSize)
        .commands {
            CommandGroup(replacing: .newItem) { }
        }
    }
}
