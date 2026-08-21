//
//  ContentView.swift
//  ESP32KeyboardConfigurator
//
//  Main view with button grid and editor panel
//

import SwiftUI

struct ContentView: View {
    @StateObject private var config = KeyboardConfig()
    @State private var selectedPage = 0
    @State private var selectedButton: (page: Int, row: Int, col: Int)?
    @State private var showExportPanel = false

    var body: some View {
        HSplitView {
            // Left panel - Button grid preview
            VStack(spacing: 0) {
                // Header
                HStack {
                    Text("ESP32 Keyboard Configurator (Waveshare 7-inch)")
                        .font(.title2)
                        .fontWeight(.bold)
                    Spacer()

                    Picker("Secondary Action", selection: $config.secondaryActionMode) {
                        ForEach(SecondaryActionMode.allCases) { mode in
                            Text(mode.displayName).tag(mode)
                        }
                    }
                    .pickerStyle(.menu)
                    .frame(width: 150)
                    .help(config.secondaryActionMode.description)

                    Picker("Theme", selection: $config.theme) {
                        ForEach(ColorTheme.allCases) { theme in
                            Text(theme.displayName).tag(theme)
                        }
                    }
                    .pickerStyle(.menu)
                    .frame(width: 200)

                    Picker("Sleep", selection: $config.sleepTimeout) {
                        Text("Disabled").tag(0)
                        Text("5 min").tag(5)
                        Text("10 min").tag(10)
                        Text("15 min").tag(15)
                    }
                    .pickerStyle(.menu)
                    .frame(width: 120)
                    .help("Screen blanks after inactivity. Touch to wake.")
                }
                .padding()

                // Page selector
                HStack(spacing: 12) {
                    ForEach(0..<4) { page in
                        Button(action: { selectedPage = page }) {
                            Text("\(page + 1)")
                                .font(.title2)
                                .fontWeight(.semibold)
                                .frame(width: 50, height: 50)
                                .background(selectedPage == page ? config.navActiveColor : config.navInactiveColor)
                                .foregroundColor(.white)
                                .cornerRadius(8)
                        }
                        .buttonStyle(.plain)
                    }
                }
                .padding(.bottom, 16)

                // Button grid (5x4)
                VStack(spacing: 8) {
                    ForEach(0..<5) { row in
                        HStack(spacing: 8) {
                            ForEach(0..<4) { col in
                                ButtonPreview(
                                    button: config.getButton(page: selectedPage, row: row, col: col) ?? ButtonConfig(),
                                    themeColor: config.getThemeColor(row: row),
                                    isSelected: selectedButton?.page == selectedPage && selectedButton?.row == row && selectedButton?.col == col
                                ) {
                                    // Toggle selection - tap again to deselect
                                    if selectedButton?.page == selectedPage && selectedButton?.row == row && selectedButton?.col == col {
                                        selectedButton = nil
                                    } else {
                                        selectedButton = (selectedPage, row, col)
                                    }
                                }
                            }
                        }
                    }
                }
                .padding()
                .background(config.backgroundColor)
                .cornerRadius(12)
                .padding()

                Spacer()

                // Export/Import buttons
                HStack {
                    Button("Import snippets.txt") {
                        importConfiguration()
                    }
                    .buttonStyle(.bordered)

                    Spacer()

                    Button("Export snippets.txt") {
                        showExportPanel = true
                    }
                    .buttonStyle(.borderedProminent)
                }
                .padding()
            }
            .frame(minWidth: 500, idealWidth: 600)

            // Right panel - Button editor
            if let selection = selectedButton {
                ButtonEditorView(
                    config: config,
                    page: selection.page,
                    row: selection.row,
                    col: selection.col,
                    selectedButton: $selectedButton
                )
                .frame(minWidth: 350, idealWidth: 400)
            } else {
                VStack {
                    Spacer()
                    Text("Select a button to edit")
                        .font(.title3)
                        .foregroundColor(.secondary)
                    Spacer()
                }
                .frame(minWidth: 350, idealWidth: 400)
            }
        }
        .frame(minWidth: 900, minHeight: 700)
        .sheet(isPresented: $showExportPanel) {
            ExportView(config: config)
        }
    }

    private func importConfiguration() {
        let panel = NSOpenPanel()
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        panel.canChooseFiles = true
        panel.allowedContentTypes = [.text]
        panel.nameFieldStringValue = "snippets.txt"

        if panel.runModal() == .OK, let url = panel.url {
            ConfigurationImporter.importFromFile(url: url, config: config)
        }
    }
}

// MARK: - Button Preview
struct ButtonPreview: View {
    let button: ButtonConfig
    let themeColor: Color
    let isSelected: Bool
    let onTap: () -> Void

    private var backgroundColor: Color {
        button.bgColor ?? themeColor
    }

    private var textColor: Color {
        button.textColor ?? backgroundColor.autoTextColor()
    }

    var body: some View {
        Button(action: onTap) {
            Text(button.label.isEmpty ? " " : button.label)
                .font(.system(size: 16, weight: .semibold))
                .foregroundColor(textColor)
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(backgroundColor)
                .cornerRadius(8)
                .overlay(
                    RoundedRectangle(cornerRadius: 8)
                        .stroke(isSelected ? Color.blue : Color.clear, lineWidth: 3)
                )
        }
        .buttonStyle(.plain)
        .frame(height: 80)
    }
}

struct ContentView_Previews: PreviewProvider {
    static var previews: some View {
        ContentView()
    }
}
