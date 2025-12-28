//
//  ColorExtensions.swift
//  ESP32KeyboardConfigurator
//
//  Color utilities and extensions for hex conversion
//

import SwiftUI

extension Color {
    /// Initialize Color from hex string (e.g., "2196F3" or "0x2196F3")
    init(hex: String) {
        let hex = hex.trimmingCharacters(in: CharacterSet.alphanumerics.inverted)
        var int: UInt64 = 0
        Scanner(string: hex).scanHexInt64(&int)
        let r, g, b: UInt64
        switch hex.count {
        case 6: // RGB (24-bit)
            (r, g, b) = ((int >> 16) & 0xFF, (int >> 8) & 0xFF, int & 0xFF)
        default:
            (r, g, b) = (0, 0, 0)
        }
        self.init(
            .sRGB,
            red: Double(r) / 255.0,
            green: Double(g) / 255.0,
            blue: Double(b) / 255.0,
            opacity: 1.0
        )
    }

    /// Convert Color to hex string (RRGGBB format)
    func toHex() -> String {
        guard let components = NSColor(self).cgColor.components, components.count >= 3 else {
            return "000000"
        }
        let r = Int(components[0] * 255.0)
        let g = Int(components[1] * 255.0)
        let b = Int(components[2] * 255.0)
        return String(format: "%02X%02X%02X", r, g, b)
    }

    /// Calculate auto text color (white or black) based on background brightness
    func autoTextColor() -> Color {
        guard let components = NSColor(self).cgColor.components, components.count >= 3 else {
            return .white
        }
        let r = components[0] * 255.0
        let g = components[1] * 255.0
        let b = components[2] * 255.0

        // Luminance formula: Y = 0.299*R + 0.587*G + 0.114*B
        let brightness = (0.299 * r + 0.587 * g + 0.114 * b)

        return brightness < 128 ? .white : .black
    }

    /// Get brightness value (0-255)
    var brightness: Double {
        guard let components = NSColor(self).cgColor.components, components.count >= 3 else {
            return 0
        }
        let r = components[0] * 255.0
        let g = components[1] * 255.0
        let b = components[2] * 255.0
        return (0.299 * r + 0.587 * g + 0.114 * b)
    }
}
