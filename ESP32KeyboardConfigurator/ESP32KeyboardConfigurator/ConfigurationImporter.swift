//
//  ConfigurationImporter.swift
//  ESP32KeyboardConfigurator
//
//  Import configuration from snippets.txt format
//

import Foundation
import SwiftUI

class ConfigurationImporter {
    /// Import configuration from file
    static func importFromFile(url: URL, config: KeyboardConfig) {
        do {
            let content = try String(contentsOf: url, encoding: .utf8)
            // Clear all existing buttons before import
            clearAllButtons(config: config)
            parse(content: content, config: config)
        } catch {
            print("Error reading file: \(error)")
        }
    }

    /// Clear all buttons in all pages
    private static func clearAllButtons(config: KeyboardConfig) {
        for pageIndex in 0..<4 {
            for buttonIndex in 0..<20 {
                config.pages[pageIndex].buttons[buttonIndex] = ButtonConfig()
            }
        }
    }

    /// Parse snippets.txt content
    private static func parse(content: String, config: KeyboardConfig) {
        var currentPage = -1
        var buttonIndexInPage = 0

        let lines = content.components(separatedBy: .newlines)

        for line in lines {
            let trimmed = line.trimmingCharacters(in: .whitespaces)

            // Skip empty lines and comments
            if trimmed.isEmpty || trimmed.hasPrefix("#") {
                continue
            }

            // Check for brightness marker
            if trimmed.hasPrefix("[BRIGHTNESS ") && trimmed.contains("]") {
                let endIndex = trimmed.firstIndex(of: "]") ?? trimmed.endIndex
                let brightnessStr = String(trimmed[trimmed.index(trimmed.startIndex, offsetBy: 12)..<endIndex])
                    .trimmingCharacters(in: .whitespaces)

                if let brightness = Int(brightnessStr), brightness >= 10 && brightness <= 100 {
                    config.brightness = Double(brightness)
                    print("☀️ Brightness set to: \(brightness)%")
                }
                continue
            }

            // Check for sleep timeout marker
            if trimmed.hasPrefix("[SLEEP ") && trimmed.contains("]") {
                let endIndex = trimmed.firstIndex(of: "]") ?? trimmed.endIndex
                let sleepStr = String(trimmed[trimmed.index(trimmed.startIndex, offsetBy: 7)..<endIndex])
                    .trimmingCharacters(in: .whitespaces)

                if let sleep = Int(sleepStr), [0, 5, 10, 15].contains(sleep) {
                    config.sleepTimeout = sleep
                    if sleep == 0 {
                        print("💤 Screen sleep disabled")
                    } else {
                        print("💤 Screen sleep set to: \(sleep) minutes")
                    }
                }
                continue
            }

            // Check for secondary action mode marker (only uncommented ones)
            if trimmed.hasPrefix("[SECONDARY_ACTION ") && trimmed.contains("]") {
                let endIndex = trimmed.firstIndex(of: "]") ?? trimmed.endIndex
                let modeStr = String(trimmed[trimmed.index(trimmed.startIndex, offsetBy: 18)..<endIndex])
                    .trimmingCharacters(in: .whitespaces)

                if let mode = parseSecondaryActionMode(modeStr) {
                    config.secondaryActionMode = mode
                    print("⚡ Secondary action mode set to: \(mode.displayName)")
                }
                continue
            }

            // Check for theme marker (only uncommented ones)
            if trimmed.hasPrefix("[THEME ") && trimmed.contains("]") {
                let endIndex = trimmed.firstIndex(of: "]") ?? trimmed.endIndex
                let themeStr = String(trimmed[trimmed.index(trimmed.startIndex, offsetBy: 7)..<endIndex])
                    .trimmingCharacters(in: .whitespaces)

                if let theme = parseTheme(themeStr) {
                    config.theme = theme
                    print("🎨 Theme set to: \(theme.displayName)")
                }
                continue
            }

            // Check for page marker
            if trimmed.hasPrefix("[PAGE ") && trimmed.hasSuffix("]") {
                let pageStr = trimmed.dropFirst(6).dropLast(1).trimmingCharacters(in: .whitespaces)
                if let pageNum = Int(pageStr), pageNum >= 1 && pageNum <= 4 {
                    currentPage = pageNum - 1
                    buttonIndexInPage = 0  // Reset button index for new page
                    print("📄 Starting PAGE \(pageNum) (index \(currentPage))")
                }
                continue
            }

            // Parse button line
            if currentPage >= 0 && buttonIndexInPage < 20 {
                // Always parse and increment, even if button is empty
                // This matches ESP32 C code behavior where every line gets a slot
                let button = parseLine(trimmed) ?? ButtonConfig()
                config.pages[currentPage].buttons[buttonIndexInPage] = button
                if !button.label.isEmpty || !button.snippet.isEmpty {
                    print("✓ Page \(currentPage + 1), Button \(buttonIndexInPage): \"\(button.label)\"")
                }
                buttonIndexInPage += 1
            }
        }
    }

    /// Parse a single button line
    private static func parseLine(_ line: String) -> ButtonConfig? {
        // Split by semicolon, but respect quoted strings
        let parts = splitCSV(line)

        // Need at least 3 parts (label, snippet, double-tap)
        // But accept lines with fewer parts as well (treat missing as empty)
        guard parts.count >= 1 else {
            return nil
        }

        let label = parts.count > 0 ? unquote(parts[0]) : ""
        let snippet = parts.count > 1 ? unquote(parts[1]) : ""
        let doubleTap = parts.count > 2 ? unquote(parts[2]) : ""

        var bgColor: Color? = nil
        var textColor: Color? = nil

        // Parse optional background color (field 4)
        if parts.count > 3 {
            let bgColorStr = unquote(parts[3])
            if !bgColorStr.isEmpty {
                bgColor = Color(hex: bgColorStr)
            }
        }

        // Parse optional text color (field 5)
        if parts.count > 4 {
            let textColorStr = unquote(parts[4])
            if !textColorStr.isEmpty {
                textColor = Color(hex: textColorStr)
            }
        }

        // IMPORTANT: Don't skip empty buttons - return them as empty ButtonConfig
        // The ESP32 expects all 20 buttons in order, empty or not
        return ButtonConfig(
            label: label,
            snippet: snippet,
            doubleTapSnippet: doubleTap,
            bgColor: bgColor,
            textColor: textColor
        )
    }

    /// Split CSV line respecting quoted strings
    private static func splitCSV(_ line: String) -> [String] {
        var parts: [String] = []
        var currentPart = ""
        var inQuotes = false

        for char in line {
            if char == "\"" {
                inQuotes.toggle()
            } else if char == ";" && !inQuotes {
                parts.append(currentPart)
                currentPart = ""
            } else {
                currentPart.append(char)
            }
        }

        if !currentPart.isEmpty {
            parts.append(currentPart)
        }

        return parts
    }

    /// Remove surrounding quotes and unescape
    private static func unquote(_ str: String) -> String {
        var result = str.trimmingCharacters(in: .whitespaces)

        if result.hasPrefix("\"") && result.hasSuffix("\"") {
            result = String(result.dropFirst().dropLast())
        }

        // Unescape quotes
        result = result.replacingOccurrences(of: "\\\"", with: "\"")

        return result
    }

    /// Parse secondary action mode string to SecondaryActionMode enum
    private static func parseSecondaryActionMode(_ str: String) -> SecondaryActionMode? {
        switch str.uppercased().replacingOccurrences(of: "-", with: "_") {
        case "DOUBLE_TAP", "0": return .doubleTap
        case "LONG_PRESS", "1": return .longPress
        default: return nil
        }
    }

    /// Parse theme string to ColorTheme enum
    private static func parseTheme(_ str: String) -> ColorTheme? {
        switch str.uppercased() {
        case "BLUE", "0": return .blue
        case "GREEN", "1": return .green
        case "ORANGE", "2": return .orange
        case "PURPLE", "3": return .purple
        case "RED", "4": return .red
        case "TEAL", "5": return .teal
        case "CUSTOM", "6": return .custom
        default: return nil
        }
    }
}
