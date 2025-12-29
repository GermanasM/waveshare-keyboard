//
//  ButtonEditorView.swift
//  ESP32KeyboardConfigurator
//
//  Editor panel for individual button configuration with hidden text fields
//

import SwiftUI

struct ButtonEditorView: View {
    @ObservedObject var config: KeyboardConfig
    let page: Int
    let row: Int
    let col: Int
    @Binding var selectedButton: (page: Int, row: Int, col: Int)?

    @State private var label: String = ""
    @State private var snippet: String = ""
    @State private var doubleTapSnippet: String = ""
    @State private var customBgColor: Color?
    @State private var customTextColor: Color?
    @State private var useCustomBg = false
    @State private var useCustomText = false
    @State private var copiedButton: ButtonConfig?
    @State private var copiedFormat: (bgColor: Color?, textColor: Color?)? = nil
    @State private var showSavedIndicator = false

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 20) {
                // Header with navigation
                HStack {
                    VStack(alignment: .leading) {
                        HStack {
                            Text("Edit Button")
                                .font(.title2)
                                .fontWeight(.bold)

                            if showSavedIndicator {
                                HStack(spacing: 4) {
                                    Image(systemName: "checkmark.circle.fill")
                                        .foregroundColor(.green)
                                    Text("Saved")
                                        .font(.caption)
                                        .foregroundColor(.green)
                                }
                                .transition(.opacity)
                            }
                        }

                        Text("Page \(page + 1), Row \(row + 1), Column \(col + 1)")
                            .font(.subheadline)
                            .foregroundColor(.secondary)

                        Text("Changes are saved automatically")
                            .font(.caption)
                            .foregroundColor(.secondary)
                    }

                    Spacer()

                    // Navigation controls
                    VStack(spacing: 8) {
                        // Up arrow
                        Button(action: navigatePrevious) {
                            Image(systemName: "chevron.up")
                                .font(.title2)
                        }
                        .buttonStyle(.bordered)
                        .disabled(!hasPreviousButton())
                        .help("Previous button")

                        // Down arrow
                        Button(action: navigateNext) {
                            Image(systemName: "chevron.down")
                                .font(.title2)
                        }
                        .buttonStyle(.bordered)
                        .disabled(!hasNextButton())
                        .help("Next button")
                    }
                }

                // Action buttons
                HStack(spacing: 12) {
                    Button(action: clearButton) {
                        Label("Clear", systemImage: "trash")
                    }
                    .buttonStyle(.bordered)
                    .help("Clear all button content")

                    Button(action: copyButton) {
                        Label("Copy", systemImage: "doc.on.doc")
                    }
                    .buttonStyle(.bordered)
                    .help("Copy button configuration")

                    Button(action: pasteButton) {
                        Label("Paste", systemImage: "doc.on.clipboard")
                    }
                    .buttonStyle(.bordered)
                    .disabled(ButtonClipboard.shared.copiedButton == nil)
                    .help("Paste button configuration")
                }

                // Format Painter buttons
                HStack(spacing: 12) {
                    Button(action: pickFormat) {
                        Label("Pick Format", systemImage: "eyedropper")
                    }
                    .buttonStyle(.bordered)
                    .help("Copy colors from this button")

                    Button(action: applyFormat) {
                        Label("Apply Format", systemImage: "paintbrush")
                    }
                    .buttonStyle(.bordered)
                    .disabled(copiedFormat == nil)
                    .help("Paste colors to this button")

                    if copiedFormat != nil {
                        Text("Format ready")
                            .font(.caption)
                            .foregroundColor(.green)
                    }
                }

                Divider()

                // Label input
                VStack(alignment: .leading, spacing: 8) {
                    Text("Label (max 16 chars)")
                        .font(.headline)
                    TextField("Button label", text: $label)
                        .textFieldStyle(.roundedBorder)
                        .onChange(of: label) { newValue in
                            if newValue.count > 16 {
                                label = String(newValue.prefix(16))
                            }
                            saveButton()
                        }
                }

                // Snippet input
                VStack(alignment: .leading, spacing: 8) {
                    Text("Snippet Text")
                        .font(.headline)

                    TextEditor(text: $snippet)
                        .font(.system(.body, design: .monospaced))
                        .frame(height: 80)
                        .border(Color.gray.opacity(0.2))
                        .onChange(of: snippet) { _ in saveButton() }

                    Text("Escape sequences: \\n (Enter), \\t (Tab), \\e (Esc), \\l \\r \\u \\d (Arrows)")
                        .font(.caption)
                        .foregroundColor(.secondary)
                    Text("Modifiers: ^c (Ctrl+C), @m (Ctrl+Alt+M), #a (Shift+A)")
                        .font(.caption)
                        .foregroundColor(.secondary)
                }

                // Double-tap snippet input
                VStack(alignment: .leading, spacing: 8) {
                    Text("Double-Tap Snippet (optional)")
                        .font(.headline)

                    TextEditor(text: $doubleTapSnippet)
                        .font(.system(.body, design: .monospaced))
                        .frame(height: 60)
                        .border(Color.gray.opacity(0.2))
                        .onChange(of: doubleTapSnippet) { _ in saveButton() }
                }

                Divider()

                // Custom background color
                VStack(alignment: .leading, spacing: 8) {
                    Toggle("Use Custom Background Color", isOn: $useCustomBg)
                        .font(.headline)
                        .onChange(of: useCustomBg) { newValue in
                            if !newValue {
                                customBgColor = nil
                            } else if customBgColor == nil {
                                customBgColor = config.getThemeColor(row: row)
                            }
                            saveButton()
                        }

                    if useCustomBg {
                        ColorPicker("Background Color", selection: Binding(
                            get: { customBgColor ?? config.getThemeColor(row: row) },
                            set: { customBgColor = $0; saveButton() }
                        ))
                        .padding(.leading)

                        if let bgColor = customBgColor {
                            HStack {
                                Text("Hex:")
                                    .foregroundColor(.secondary)
                                Text(bgColor.toHex())
                                    .font(.system(.body, design: .monospaced))
                                    .textSelection(.enabled)
                            }
                            .padding(.leading)
                        }
                    } else {
                        Text("Using theme color: \(config.getThemeColor(row: row).toHex())")
                            .font(.caption)
                            .foregroundColor(.secondary)
                            .padding(.leading)
                    }
                }

                // Custom text color
                VStack(alignment: .leading, spacing: 8) {
                    Toggle("Use Custom Text Color", isOn: $useCustomText)
                        .font(.headline)
                        .onChange(of: useCustomText) { newValue in
                            if !newValue {
                                customTextColor = nil
                            } else if customTextColor == nil {
                                let bg = customBgColor ?? config.getThemeColor(row: row)
                                customTextColor = bg.autoTextColor()
                            }
                            saveButton()
                        }

                    if useCustomText {
                        ColorPicker("Text Color", selection: Binding(
                            get: {
                                customTextColor ?? (customBgColor ?? config.getThemeColor(row: row)).autoTextColor()
                            },
                            set: { customTextColor = $0; saveButton() }
                        ))
                        .padding(.leading)

                        if let textColor = customTextColor {
                            HStack {
                                Text("Hex:")
                                    .foregroundColor(.secondary)
                                Text(textColor.toHex())
                                    .font(.system(.body, design: .monospaced))
                                    .textSelection(.enabled)
                            }
                            .padding(.leading)
                        }
                    } else {
                        let bg = customBgColor ?? config.getThemeColor(row: row)
                        Text("Auto: \(bg.autoTextColor() == .white ? "White" : "Black") (based on brightness)")
                            .font(.caption)
                            .foregroundColor(.secondary)
                            .padding(.leading)
                    }
                }

                Spacer()
            }
            .padding()
        }
        .onAppear {
            loadButton()
        }
        .onChange(of: page) { _ in loadButton() }
        .onChange(of: row) { _ in loadButton() }
        .onChange(of: col) { _ in loadButton() }
    }

    private func loadButton() {
        if let button = config.getButton(page: page, row: row, col: col) {
            label = button.label
            snippet = button.snippet
            doubleTapSnippet = button.doubleTapSnippet
            customBgColor = button.bgColor
            customTextColor = button.textColor
            useCustomBg = button.bgColor != nil
            useCustomText = button.textColor != nil
        }
    }

    private func saveButton() {
        let button = ButtonConfig(
            label: label,
            snippet: snippet,
            doubleTapSnippet: doubleTapSnippet,
            bgColor: useCustomBg ? customBgColor : nil,
            textColor: useCustomText ? customTextColor : nil
        )
        config.setButton(page: page, row: row, col: col, button: button)

        // Show saved indicator
        withAnimation {
            showSavedIndicator = true
        }

        // Hide after 1.5 seconds
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.5) {
            withAnimation {
                showSavedIndicator = false
            }
        }
    }

    private func clearButton() {
        label = ""
        snippet = ""
        doubleTapSnippet = ""
        customBgColor = nil
        customTextColor = nil
        useCustomBg = false
        useCustomText = false
        saveButton()
    }

    private func copyButton() {
        if let button = config.getButton(page: page, row: row, col: col) {
            ButtonClipboard.shared.copiedButton = button
        }
    }

    private func pasteButton() {
        if let copied = ButtonClipboard.shared.copiedButton {
            label = copied.label
            snippet = copied.snippet
            doubleTapSnippet = copied.doubleTapSnippet
            customBgColor = copied.bgColor
            customTextColor = copied.textColor
            useCustomBg = copied.bgColor != nil
            useCustomText = copied.textColor != nil
            saveButton()
        }
    }

    // MARK: - Format Painter Methods

    private func pickFormat() {
        // Copy only the colors from the current button
        // Store both the colors AND whether custom colors are enabled
        copiedFormat = (
            bgColor: useCustomBg ? customBgColor : nil,
            textColor: useCustomText ? customTextColor : nil
        )
    }

    private func applyFormat() {
        // Apply only the colors to the current button
        // This will NOT change the label, snippet, or doubleTapSnippet
        guard let format = copiedFormat else { return }

        // Get the current button to preserve its content
        guard let currentButton = config.getButton(page: page, row: row, col: col) else { return }

        // Create a new button with the current content but with new colors
        let updatedButton = ButtonConfig(
            label: currentButton.label,
            snippet: currentButton.snippet,
            doubleTapSnippet: currentButton.doubleTapSnippet,
            bgColor: format.bgColor,
            textColor: format.textColor
        )

        // Update the configuration directly
        config.setButton(page: page, row: row, col: col, button: updatedButton)

        // CRITICAL: Reload ALL state variables from the updated button
        // This ensures label/snippet/doubleTapSnippet match what's in config
        // and prevents stale state from overwriting content on next edit
        label = updatedButton.label
        snippet = updatedButton.snippet
        doubleTapSnippet = updatedButton.doubleTapSnippet
        customBgColor = format.bgColor
        customTextColor = format.textColor
        useCustomBg = format.bgColor != nil
        useCustomText = format.textColor != nil

        // Show saved indicator
        withAnimation {
            showSavedIndicator = true
        }

        // Hide after 1.5 seconds
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.5) {
            withAnimation {
                showSavedIndicator = false
            }
        }
    }

    // MARK: - Navigation Methods

    private func hasPreviousButton() -> Bool {
        let currentIndex = buttonLinearIndex()
        return currentIndex > 0
    }

    private func hasNextButton() -> Bool {
        let currentIndex = buttonLinearIndex()
        return currentIndex < 79  // 4 pages × 20 buttons = 80 total (0-79)
    }

    private func buttonLinearIndex() -> Int {
        // Convert (page, row, col) to linear index 0-79
        return page * 20 + row * 4 + col
    }

    private func navigatePrevious() {
        let currentIndex = buttonLinearIndex()
        if currentIndex > 0 {
            let newIndex = currentIndex - 1
            let newPage = newIndex / 20
            let newRow = (newIndex % 20) / 4
            let newCol = newIndex % 4
            selectedButton = (newPage, newRow, newCol)
        }
    }

    private func navigateNext() {
        let currentIndex = buttonLinearIndex()
        if currentIndex < 79 {
            let newIndex = currentIndex + 1
            let newPage = newIndex / 20
            let newRow = (newIndex % 20) / 4
            let newCol = newIndex % 4
            selectedButton = (newPage, newRow, newCol)
        }
    }
}

// MARK: - Button Clipboard (shared across app)
class ButtonClipboard {
    static let shared = ButtonClipboard()
    var copiedButton: ButtonConfig?

    private init() {}
}
