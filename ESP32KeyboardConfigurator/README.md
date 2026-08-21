# ESP32 Keyboard Configurator

macOS application for configuring the ESP32-S3 BLE HID Keyboard with visual color theming.

Target in this repo: Waveshare 7-inch board firmware profile (`800x480` for SKU 27078).
The configurator itself is display-size agnostic and edits only `snippets.txt`.

## Features

- **Visual Button Grid Preview**: See exactly how your keyboard will look
- **7 Predefined Color Themes**: Professional Material Design color palettes
- **Per-Button Color Customization**: Override theme colors for individual buttons
- **Automatic Text Color**: Smart white/black text selection based on background brightness
- **Hidden Snippet Text**: Keep your snippets private with show/hide toggle
- **Import/Export**: Load and save `snippets.txt` configuration files

## Requirements

- macOS 13.0 or later
- Xcode 15.0 or later

## Getting Started

1. Open `ESP32KeyboardConfigurator.xcodeproj` in Xcode
2. Build and run (⌘R)
3. Select a theme from the dropdown
4. Click buttons in the grid to edit them
5. Export to `snippets.txt` and copy to your SD card

## Usage

### Creating Buttons

1. Click any button in the 5x4 grid
2. Enter label text (max 16 characters)
3. Click the eye icon to reveal and edit snippet text
4. Optionally add a double-tap snippet
5. Toggle custom colors if desired

### Choosing Colors

- **Use Theme Colors**: Leave custom colors disabled - buttons will use the selected theme
- **Custom Background**: Enable to pick a custom background color with the color picker
- **Custom Text**: Enable to manually choose text color (otherwise auto white/black)

### Escape Sequences

Use these in your snippets:
- `\n` - Enter key
- `\t` - Tab key
- `\e` - Escape key
- `\l` `\r` `\u` `\d` - Arrow keys (left, right, up, down)
- `\b` - Backspace
- `\del` - Delete

### Special Keys

- `^c` - Ctrl+C (use ^ for Ctrl)
- `@a` - Alt+A (use @ for Alt)
- `#s` - Shift+S (use # for Shift)

### Color Themes

1. **Professional Blue** - Default business/productivity theme
2. **Nature Green** - Fresh, organic feel
3. **Warm Orange** - Energetic and friendly
4. **Royal Purple** - Elegant and sophisticated
5. **Bold Red** - Strong and attention-grabbing
6. **Modern Teal** - Contemporary and balanced
7. **Custom Gray** - Neutral base for full customization

## File Format

The app exports to the same `snippets.txt` format used by the ESP32 device:

```
"Label";"Snippet";"Double-tap snippet";"BG_COLOR";"TEXT_COLOR"
```

Example:
```
[PAGE 1]
"Hello";"Hello World\n";""
"Save";"^s";"";""
"Custom";"test";"";"FF9800";"FFFFFF"
```

## Security

- All snippet text is hidden by default (shown as bullets •••)
- Click the eye icon to reveal/edit text
- No cloud storage - all data stays on your Mac
- Export files are plain text for easy SD card copying

## Tips

1. Use theme colors for consistency across pages
2. Reserve custom colors for important or dangerous actions
3. Test contrast - make sure text is readable on chosen backgrounds
4. Use Material Design color palettes for professional results
5. Import existing `snippets.txt` files to edit them visually

## Color Reference

Hex colors use RRGGBB format:
- Red: `FF0000`
- Green: `00FF00`
- Blue: `0000FF`
- White: `FFFFFF`
- Black: `000000`

Use tools like [color.adobe.com](https://color.adobe.com) to find perfect color combinations.

## Support

For issues or questions about the ESP32 device firmware, see the main project documentation.

## Hardware Notes

- This app does not configure LCD timings, touch controller type, or pin mapping.
- LCD/touch pins and panel timing must be set in firmware (`main/` sources).
