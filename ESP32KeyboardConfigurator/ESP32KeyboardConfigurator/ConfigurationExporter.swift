//
//  ConfigurationExporter.swift
//  ESP32KeyboardConfigurator
//
//  Export configuration to snippets.txt format
//

import Foundation
import SwiftUI

class ConfigurationExporter {
    /// Generate snippets.txt content from configuration
    static func export(config: KeyboardConfig) -> String {
        var output = """
        # ESP32-S3 BLE HID Keyboard Configuration
        # Save this file as "snippets.txt" on your SD card root directory
        #
        # Format: "Label";"Snippet";"Double-tap snippet";"BG_COLOR";"TEXT_COLOR"
        #
        # - Label: Text shown on button (max 16 chars)
        # - Snippet: Text/keys to send on single tap
        # - Double-tap: Text/keys to send on double tap (optional)
        # - BG_COLOR: Button background color in hex RRGGBB (optional, uses theme if empty)
        # - TEXT_COLOR: Button text color in hex RRGGBB (optional, auto white/black if empty)
        #
        # Escape sequences:
        #   \\n = Enter    \\t = Tab      \\e = Escape
        #   \\l = Left     \\r = Right    \\u = Up       \\d = Down
        #   \\b = Backspace   \\del = Delete
        #
        # Special keys:
        #   ^c = Ctrl+C   ^v = Ctrl+V   ^s = Ctrl+S
        #   Use ^ for Ctrl, @ for Alt, # for Shift

        # ===== SECONDARY ACTION MODE =====
        # Choose double-tap (tap twice quickly) or long-press (hold 500ms) for secondary action
        # Uncomment ONE mode below (leave the other commented with #)
        #
        """

        // Generate secondary action mode lines with only the selected mode uncommented
        let selectedMode = config.secondaryActionMode
        for mode in SecondaryActionMode.allCases {
            if mode.rawValue == selectedMode.rawValue {
                output += "[SECONDARY_ACTION \(mode.rawValue)]  # \(mode.description)\n"
            } else {
                output += "# [SECONDARY_ACTION \(mode.rawValue)]  # \(mode.description)\n"
            }
        }

        output += "\n"

        output += """
        # ===== THEME SELECTION =====
        # Uncomment ONE theme below to change button colors (leave others commented with #)
        # Custom colors (BG_COLOR/TEXT_COLOR) in button definitions override theme colors
        #
        """

        // Generate theme lines with only the selected theme uncommented
        let selectedTheme = config.theme
        for theme in ColorTheme.allCases {
            if theme.rawValue == selectedTheme.rawValue {
                output += "[THEME \(themeKeyword(theme))]  # \(theme.displayName)\n"
            } else {
                output += "# [THEME \(themeKeyword(theme))]  # \(theme.displayName)\n"
            }
        }

        output += "\n"

        output += """
        # ===== SCREEN SLEEP TIMEOUT =====
        # Screen blanks after inactivity. Touch to wake up.
        # Valid values: 0 (disabled), 5, 10, or 15 minutes
        #
        """

        output += "[SLEEP \(config.sleepTimeout)]  # "
        if config.sleepTimeout == 0 {
            output += "Screen sleep disabled\n"
        } else {
            output += "Sleep after \(config.sleepTimeout) minutes of inactivity\n"
        }

        output += "\n"

        // Export each page
        for pageIndex in 0..<4 {
            output += "\n[PAGE \(pageIndex + 1)]\n"

            let page = config.pages[pageIndex]
            for buttonIndex in 0..<20 {
                let button = page.buttons[buttonIndex]

                // IMPORTANT: Export ALL buttons in order, even empty ones
                // The ESP32 expects all 20 buttons to maintain grid positions

                // Escape the snippet strings
                let escapedSnippet = escapeForExport(button.snippet)
                let escapedDoubleTap = escapeForExport(button.doubleTapSnippet)

                // Build the line
                var line = "\"\(button.label)\";\"\(escapedSnippet)\";\"\(escapedDoubleTap)\""

                // Add custom colors if present
                if let bgColor = button.bgColor {
                    line += ";\"\(bgColor.toHex())\""
                } else {
                    line += ";\"\""
                }

                if let textColor = button.textColor {
                    line += ";\"\(textColor.toHex())\""
                } else {
                    line += ";\"\""
                }

                output += line + "\n"
            }
        }

        return output
    }

    /// Convert ColorTheme to keyword string (e.g., .blue -> "BLUE")
    private static func themeKeyword(_ theme: ColorTheme) -> String {
        switch theme {
        case .blue: return "BLUE"
        case .green: return "GREEN"
        case .orange: return "ORANGE"
        case .purple: return "PURPLE"
        case .red: return "RED"
        case .teal: return "TEAL"
        case .custom: return "CUSTOM"
        }
    }

    /// Escape special characters for export (reverse of parse)
    private static func escapeForExport(_ text: String) -> String {
        var result = text
        // Note: In the file format, escape sequences are written as \\n, \\t, etc.
        // These are literal backslash followed by letter in the file
        // The C parser will interpret them, so we keep them as-is
        // Just escape quotes
        result = result.replacingOccurrences(of: "\"", with: "\\\"")
        return result
    }

    /// Save configuration to file
    static func saveToFile(config: KeyboardConfig, url: URL) throws {
        let content = export(config: config)
        try content.write(to: url, atomically: true, encoding: .utf8)
    }
}

// MARK: - Export View
struct ExportView: View {
    let config: KeyboardConfig
    @Environment(\.dismiss) var dismiss
    @State private var exportText = ""

    var body: some View {
        VStack(spacing: 20) {
            Text("Export Configuration")
                .font(.title2)
                .fontWeight(.bold)

            Text("Copy this content to snippets.txt on your SD card")
                .foregroundColor(.secondary)

            ScrollView {
                Text(exportText)
                    .font(.system(.body, design: .monospaced))
                    .textSelection(.enabled)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding()
                    .background(Color.gray.opacity(0.1))
                    .cornerRadius(8)
            }

            HStack {
                Button("Copy to Clipboard") {
                    NSPasteboard.general.clearContents()
                    NSPasteboard.general.setString(exportText, forType: .string)
                }
                .buttonStyle(.bordered)

                Spacer()

                Button("Save to File...") {
                    saveToFile()
                }
                .buttonStyle(.borderedProminent)

                Button("Close") {
                    dismiss()
                }
                .buttonStyle(.bordered)
            }
        }
        .padding()
        .frame(width: 700, height: 600)
        .onAppear {
            exportText = ConfigurationExporter.export(config: config)
        }
    }

    private func saveToFile() {
        let panel = NSSavePanel()
        panel.allowedContentTypes = [.text]
        panel.nameFieldStringValue = "snippets.txt"

        if panel.runModal() == .OK, let url = panel.url {
            do {
                try ConfigurationExporter.saveToFile(config: config, url: url)
                dismiss()
            } catch {
                print("Error saving file: \(error)")
            }
        }
    }
}
