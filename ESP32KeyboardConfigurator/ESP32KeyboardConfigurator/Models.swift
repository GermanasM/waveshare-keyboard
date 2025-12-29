//
//  Models.swift
//  ESP32KeyboardConfigurator
//
//  Data models for ESP32-S3 BLE HID Keyboard configuration
//

import Foundation
import SwiftUI

// MARK: - Secondary Action Mode
enum SecondaryActionMode: String, CaseIterable, Identifiable {
    case doubleTap = "DOUBLE_TAP"
    case longPress = "LONG_PRESS"

    var id: String { rawValue }

    var displayName: String {
        switch self {
        case .doubleTap: return "Double-Tap"
        case .longPress: return "Long-Press"
        }
    }

    var description: String {
        switch self {
        case .doubleTap: return "Tap twice quickly for secondary action"
        case .longPress: return "Hold button for 500ms for secondary action"
        }
    }
}

// MARK: - Color Theme
enum ColorTheme: String, CaseIterable, Identifiable {
    case blue = "THEME_BLUE"
    case green = "THEME_GREEN"
    case orange = "THEME_ORANGE"
    case purple = "THEME_PURPLE"
    case red = "THEME_RED"
    case teal = "THEME_TEAL"
    case custom = "THEME_CUSTOM"

    var id: String { rawValue }

    var displayName: String {
        switch self {
        case .blue: return "Professional Blue"
        case .green: return "Nature Green"
        case .orange: return "Warm Orange"
        case .purple: return "Royal Purple"
        case .red: return "Bold Red"
        case .teal: return "Modern Teal"
        case .custom: return "Custom Gray"
        }
    }

    var colors: [Color] {
        switch self {
        case .blue:
            return [Color(hex: "2196F3"), Color(hex: "42A5F5"), Color(hex: "64B5F6"), Color(hex: "90CAF9"), Color(hex: "BBDEFB")]
        case .green:
            return [Color(hex: "4CAF50"), Color(hex: "66BB6A"), Color(hex: "81C784"), Color(hex: "A5D6A7"), Color(hex: "C8E6C9")]
        case .orange:
            return [Color(hex: "FF9800"), Color(hex: "FFA726"), Color(hex: "FFB74D"), Color(hex: "FFCC80"), Color(hex: "FFE0B2")]
        case .purple:
            return [Color(hex: "9C27B0"), Color(hex: "AB47BC"), Color(hex: "BA68C8"), Color(hex: "CE93D8"), Color(hex: "E1BEE7")]
        case .red:
            return [Color(hex: "F44336"), Color(hex: "E57373"), Color(hex: "EF5350"), Color(hex: "EF9A9A"), Color(hex: "FFCDD2")]
        case .teal:
            return [Color(hex: "009688"), Color(hex: "26A69A"), Color(hex: "4DB6AC"), Color(hex: "80CBC4"), Color(hex: "B2DFDB")]
        case .custom:
            return [Color(hex: "607D8B"), Color(hex: "78909C"), Color(hex: "90A4AE"), Color(hex: "B0BEC5"), Color(hex: "CFD8DC")]
        }
    }
}

// MARK: - Button Configuration
struct ButtonConfig: Identifiable, Codable {
    var id = UUID()
    var label: String
    var snippet: String
    var doubleTapSnippet: String
    var bgColor: Color?
    var textColor: Color?

    init(label: String = "", snippet: String = "", doubleTapSnippet: String = "", bgColor: Color? = nil, textColor: Color? = nil) {
        self.label = label
        self.snippet = snippet
        self.doubleTapSnippet = doubleTapSnippet
        self.bgColor = bgColor
        self.textColor = textColor
    }

    enum CodingKeys: String, CodingKey {
        case label, snippet, doubleTapSnippet, bgColor, textColor
    }

    func encode(to encoder: Encoder) throws {
        var container = encoder.container(keyedBy: CodingKeys.self)
        try container.encode(label, forKey: .label)
        try container.encode(snippet, forKey: .snippet)
        try container.encode(doubleTapSnippet, forKey: .doubleTapSnippet)
        try container.encodeIfPresent(bgColor?.toHex(), forKey: .bgColor)
        try container.encodeIfPresent(textColor?.toHex(), forKey: .textColor)
    }

    init(from decoder: Decoder) throws {
        let container = try decoder.container(keyedBy: CodingKeys.self)
        label = try container.decode(String.self, forKey: .label)
        snippet = try container.decode(String.self, forKey: .snippet)
        doubleTapSnippet = try container.decode(String.self, forKey: .doubleTapSnippet)

        if let hexBg = try container.decodeIfPresent(String.self, forKey: .bgColor) {
            bgColor = Color(hex: hexBg)
        }
        if let hexText = try container.decodeIfPresent(String.self, forKey: .textColor) {
            textColor = Color(hex: hexText)
        }
    }
}

// MARK: - Page Configuration
struct PageConfig: Identifiable, Codable {
    var id = UUID()
    var buttons: [ButtonConfig]

    init() {
        self.buttons = Array(repeating: ButtonConfig(), count: 20)
    }
}

// MARK: - Keyboard Configuration
class KeyboardConfig: ObservableObject {
    @Published var pages: [PageConfig]
    @Published var theme: ColorTheme
    @Published var secondaryActionMode: SecondaryActionMode
    @Published var brightness: Double
    @Published var sleepTimeout: Int  // 0=disabled, 5/10/15 minutes
    @Published var backgroundColor: Color
    @Published var navActiveColor: Color
    @Published var navInactiveColor: Color

    init() {
        self.pages = Array(repeating: PageConfig(), count: 4)
        self.theme = .blue
        self.secondaryActionMode = .doubleTap
        self.brightness = 100.0
        self.sleepTimeout = 0  // Disabled by default
        self.backgroundColor = Color(hex: "F0F0F0")
        self.navActiveColor = Color(hex: "2196F3")
        self.navInactiveColor = Color(hex: "BBBBBB")
    }

    func getButton(page: Int, row: Int, col: Int) -> ButtonConfig? {
        guard page >= 0 && page < 4 && row >= 0 && row < 5 && col >= 0 && col < 4 else {
            return nil
        }
        let index = row * 4 + col
        return pages[page].buttons[index]
    }

    func setButton(page: Int, row: Int, col: Int, button: ButtonConfig) {
        guard page >= 0 && page < 4 && row >= 0 && row < 5 && col >= 0 && col < 4 else {
            return
        }
        let index = row * 4 + col
        pages[page].buttons[index] = button
    }

    func getThemeColor(row: Int) -> Color {
        guard row >= 0 && row < 5 else {
            return Color(hex: "2196F3")
        }
        return theme.colors[row]
    }
}
