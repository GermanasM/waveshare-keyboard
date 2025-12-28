# Color Theme System Guide

## Overview

The ESP32-S3 BLE HID Keyboard now supports a comprehensive color theming system with:
- **7 predefined color themes** (Blue, Green, Orange, Purple, Red, Teal, Custom)
- **Per-button color customization** via snippets.txt
- **Automatic text color calculation** for optimal contrast
- **Themed navigation buttons**

## Predefined Themes

### THEME_BLUE (Default)
Professional blue gradient - ideal for business/productivity
- Row 0: #2196F3 (Material Blue 500)
- Row 1: #42A5F5 (Material Blue 400)
- Row 2: #64B5F6 (Material Blue 300)
- Row 3: #90CAF9 (Material Blue 200)

### THEME_GREEN
Nature-inspired green gradient
- Row 0: #4CAF50 (Material Green 500)
- Row 1: #66BB6A (Material Green 400)
- Row 2: #81C784 (Material Green 300)
- Row 3: #A5D6A7 (Material Green 200)

### THEME_ORANGE
Warm, energetic orange gradient
- Row 0: #FF9800 (Material Orange 500)
- Row 1: #FFA726 (Material Orange 400)
- Row 2: #FFB74D (Material Orange 300)
- Row 3: #FFCC80 (Material Orange 200)

### THEME_PURPLE
Royal purple gradient
- Row 0: #9C27B0 (Material Purple 500)
- Row 1: #AB47BC (Material Purple 400)
- Row 2: #BA68C8 (Material Purple 300)
- Row 3: #CE93D8 (Material Purple 200)

### THEME_RED
Bold red gradient
- Row 0: #F44336 (Material Red 500)
- Row 1: #E57373 (Material Red 300)
- Row 2: #EF5350 (Material Red 400)
- Row 3: #E57373 (Material Red 300)

### THEME_TEAL
Modern teal gradient
- Row 0: #009688 (Material Teal 500)
- Row 1: #26A69A (Material Teal 400)
- Row 2: #4DB6AC (Material Teal 300)
- Row 3: #80CBC4 (Material Teal 200)

### THEME_CUSTOM
Gray gradient - use with per-button custom colors
- Row 0: #607D8B
- Row 1: #78909C
- Row 2: #90A4AE
- Row 3: #B0BEC5

## Configuration File Format

### Basic Format (uses theme colors)
```
"Label";"Snippet";"Double-tap snippet"
```

### With Custom Colors
```
"Label";"Snippet";"Double-tap snippet";"BG_COLOR";"TEXT_COLOR"
```

### Color Format
- Hex RGB values: `RRGGBB` or `0xRRGGBB`
- Examples: `"2196F3"`, `"0xFF9800"`, `"4CAF50"`
- Leave empty `""` to use theme/auto colors

## Example snippets.txt

```
# ESP32-S3 Keyboard Configuration with Colors
# Format: "Label";"Snippet";"Double-tap";"BG_Color";"Text_Color"

[PAGE 1]
# Default theme colors (Blue gradient)
"Hello";"Hello World\n";""
"Email";"user@example.com";""
"Phone";"+1-555-0123";""
"Save";"^s";""

# Row 2 - custom green buttons for "go" actions
"Run";"npm start\n";"";"4CAF50"
"Build";"npm run build\n";"";"66BB6A"
"Test";"npm test\n";"";"81C784"
"Deploy";"./deploy.sh\n";"";"A5D6A7"

# Row 3 - custom red buttons for dangerous actions
"Stop";"^c";"";"F44336";"FFFFFF"
"Kill";"killall node\n";"";"E57373"
"Delete";"rm -rf ";"";"EF5350"
"Reset";"git reset --hard\n";"";"E57373"

# Row 4 - custom colors for special functions
"⭐";"⭐";"";"FFD700";"000000"
"❤️";"❤️";"";"FF1744";"FFFFFF"
"✓";"✓";"";"00C853";"FFFFFF"
"✗";"✗";"";"D50000";"FFFFFF"

[PAGE 2]
# Programming shortcuts with custom colors
"func";"function () {\n\t\n}\u";"async function () {\n\t\n}\u";"673AB7"
"class";"class MyClass {\n\t\n}\u";"export class MyClass {\n\t\n}\u";"512DA8"
"const";"const  = ";"let  = ";"7E57C2"
"arrow";"() => ";"async () => ";"9575CD"

"if";"if () {\n\t\n}\u";"";"3F51B5"
"for";"for (let i = 0; i < ; i++) {\n\t\n}\u";"";"5C6BC0"
"while";"while () {\n\t\n}\u";"";"7986CB"
"try";"try {\n\t\n} catch (e) {\n\t\n}\u";"";"9FA8DA"

"log";"console.log();\l";"console.error();\l";"FF6F00"
"debug";"debugger;\n";"";"FF8F00"
"todo";"// TODO: ";"";"FFA000"
"fix";"// FIXME: ";"";"FFB300"

[PAGE 3]
# Git commands with matching colors
"add";"git add .";"";"00C853"
"commit";"git commit -m \"\";\l";"git commit --amend -m \"\";\l";"00E676"
"push";"git push";"";"69F0AE"
"pull";"git pull";"";"B9F6CA"

"status";"git status\n";"";"2196F3"
"diff";"git diff\n";"";"42A5F5"
"log";"git log --oneline\n";"";"64B5F6"
"branch";"git branch\n";"";"90CAF9"

"stash";"git stash\n";"git stash pop\n";"FF6F00"
"reset";"git reset ";"";"FF9800"
"revert";"git revert ";"";"FFA726"
"clean";"git clean -fd\n";"";"FFCC80"

[PAGE 4]
# Mixed utility buttons
"Copy";"^c";""
"Paste";"^v";""
"Cut";"^x";""
"Undo";"^z";""

"Find";"^f";""
"Replace";"^h";""
"Save";"^s";""
"SaveAll";"^\\s";""

"Tab";"\\t";""
"Enter";"\\n";""
"Esc";"\\e";""
"Del";"\\del";""

"Up";"\\u";""
"Down";"\\d";""
"Left";"\\l";""
"Right";"\\r";""
```

## Global Theme Configuration (Future Enhancement)

In the future, you'll be able to set the global theme in snippets.txt like this:

```
# Global settings (at top of file)
[THEME]
theme=THEME_GREEN
background=F0F0F0
nav_active=4CAF50
nav_inactive=BBBBBB

[PAGE 1]
...
```

## Automatic Text Color

The system automatically calculates whether to use white or black text based on background brightness using the standard luminance formula:

```
Luminance = 0.299*R + 0.587*G + 0.114*B
```

- Bright backgrounds (luminance ≥ 128) → Black text (#000000)
- Dark backgrounds (luminance < 128) → White text (#FFFFFF)

You can override this by specifying a text color explicitly.

## Tips

1. **Use theme colors for consistency** - leave color fields empty
2. **Customize important buttons** - use red for dangerous actions, green for safe actions
3. **Test contrast** - make sure text is readable on your chosen background
4. **Use hex color pickers** - tools like [color.adobe.com](https://color.adobe.com) help choose colors
5. **Material Design colors** - [material.io/design/color](https://material.io/design/color) provides great palettes

## Technical Details

- Background color: `0xRRGGBB` (24-bit RGB)
- Text color: `0xRRGGBB` (24-bit RGB)
- Value `0` means "use default" (theme or auto-calculated)
- Colors are parsed with `strtoul()` supporting `0x` prefix
- Theme changed by modifying `snippet_config.theme` enum value
