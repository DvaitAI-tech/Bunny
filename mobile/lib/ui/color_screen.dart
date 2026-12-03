// Colour picker for a bunny with a colour screen (ST7789): automatic (the
// bunny colours the face by mood), a preset pair, or two hues picked with the
// sliders. The bunny stores the choice (SET_COLOR) and the app reads it back
// (GET_COLOR), so this only works while connected.
// Reached from the Device screen, like the other sub-screens.
import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../app/app_state.dart';
import '../app/theme.dart';
import '../model/face.dart';
import '../protocol/bunny.dart';
import 'widgets/common.dart';
import 'widgets/oled.dart';

class ColorPreset {
  final String name;
  final int top, bottom; // RGB565
  const ColorPreset(this.name, this.top, this.bottom);
}

int _c(int r, int g, int b) => DisplayColor.rgb565(r, g, b);

final List<ColorPreset> colorPresets = [
  ColorPreset('Ice', _c(0, 220, 255), _c(60, 110, 255)),
  ColorPreset('Sunset', _c(255, 200, 0), _c(255, 40, 90)),
  ColorPreset('Lime', _c(190, 255, 0), _c(0, 200, 120)),
  ColorPreset('Candy', _c(255, 90, 170), _c(110, 100, 255)),
  ColorPreset('Fire', _c(255, 230, 0), _c(255, 40, 20)),
  ColorPreset('Aurora', _c(0, 255, 160), _c(160, 60, 255)),
  ColorPreset('Rose', _c(255, 120, 180), _c(255, 30, 60)),
  ColorPreset('Ocean', _c(0, 255, 255), _c(0, 80, 255)),
  ColorPreset('Gold', _c(255, 210, 0), _c(255, 140, 0)),
  ColorPreset('Mint', _c(160, 255, 220), _c(0, 200, 180)),
  ColorPreset('White', _c(255, 255, 255), _c(255, 255, 255)),
  ColorPreset('Red', _c(255, 40, 20), _c(255, 40, 20)),
];

Color _color(int rgb565) => Color(0xFF000000 | DisplayColor.rgb888(rgb565));

int _hueOf(int rgb565) => HSVColor.fromColor(_color(rgb565)).hue.round() % 360;

int _fromHue(int hue) {
  final c = HSVColor.fromAHSV(1, hue.toDouble() % 360, 1, 1).toColor();
  return DisplayColor.rgb565(
    (c.r * 255).round(),
    (c.g * 255).round(),
    (c.b * 255).round(),
  );
}

/// One line for the Device screen row.
String colorSummary(AppState app) {
  final c = app.color;
  if (!app.connected) return 'Connect the bunny to change it';
  if (c == null) return 'Needs newer bunny firmware';
  if (!c.hasColor) return 'This bunny has a one-colour screen';
  if (!c.custom) return 'Automatic (follows the mood)';
  for (final p in colorPresets) {
    if (p.top == c.top && p.bottom == c.bottom) return p.name;
  }
  return 'Custom';
}

class ColorScreen extends StatefulWidget {
  const ColorScreen({super.key});

  @override
  State<ColorScreen> createState() => _ColorScreenState();
}

class _ColorScreenState extends State<ColorScreen> {
  // Slider positions while dragging; null = follow the bunny's colour.
  int? _topHue, _bottomHue;

  Future<void> _send(bool custom, [int top = 0xFFFF, int bottom = 0xFFFF]) async {
    await guard(context, () => context.read<AppState>().setColor(custom: custom, top: top, bottom: bottom));
    if (mounted) setState(() => _topHue = _bottomHue = null);
  }

  @override
  Widget build(BuildContext context) {
    final app = context.watch<AppState>();
    final c = app.color;
    final usable = app.connected && c != null && c.hasColor;
    final String status;
    if (!app.connected) {
      status = 'The bunny is not connected. Its colour is stored on the bunny, so connect it to change it.';
    } else if (c == null) {
      status = 'This bunny\'s firmware has no colour support. Flash the latest firmware from the desktop app.';
    } else if (!c.hasColor) {
      status = 'This bunny has a one-colour screen. Colours need the colour (TFT) screen.';
    } else {
      status = 'Tap a colour to show it on the bunny. Automatic lets the bunny colour its face by mood.';
    }
    final custom = usable && c.custom;
    final topHue = _topHue ?? (custom ? _hueOf(c.top) : 190);
    final bottomHue = _bottomHue ?? (custom ? _hueOf(c.bottom) : 230);
    final dragging = _topHue != null || _bottomHue != null;
    final OledTint? tint = dragging ? (_color(_fromHue(topHue)), _color(_fromHue(bottomHue))) : oledTintOf(c);

    return Scaffold(
      appBar: AppBar(title: const Text('Colour')),
      body: ListView(
        padding: const EdgeInsets.fromLTRB(16, 4, 16, 24),
        children: [
          Text(
            status,
            key: const Key('color-status'),
            style: const TextStyle(fontSize: 12, color: NixxaColors.text2, height: 1.4),
          ),
          const SizedBox(height: 12),
          OledBezel(
            child: OledPreview(
              face: app.activeFace?.face ?? const FaceDef(),
              drawing: app.activeFace?.drawing,
              tint: tint,
            ),
          ),
          const SectionLabel('Colours'),
          GridView.count(
            shrinkWrap: true,
            physics: const NeverScrollableScrollPhysics(),
            crossAxisCount: 3,
            mainAxisSpacing: 10,
            crossAxisSpacing: 10,
            childAspectRatio: 1.25,
            children: [
              _tile(
                key: const Key('color-auto'),
                name: 'Automatic',
                selected: usable && !c.custom,
                enabled: usable,
                swatch: const BoxDecoration(
                  gradient: SweepGradient(
                    colors: [
                      Color(0xFFFF3B30),
                      Color(0xFFFFD60A),
                      Color(0xFF32D74B),
                      Color(0xFF00DCFF),
                      Color(0xFFBF5AF2),
                      Color(0xFFFF3B30),
                    ],
                  ),
                ),
                onTap: () => _send(false),
              ),
              for (var i = 0; i < colorPresets.length; i++)
                _tile(
                  key: Key('color-preset-$i'),
                  name: colorPresets[i].name,
                  selected: custom && c.top == colorPresets[i].top && c.bottom == colorPresets[i].bottom,
                  enabled: usable,
                  swatch: BoxDecoration(
                    gradient: LinearGradient(
                      begin: Alignment.topCenter,
                      end: Alignment.bottomCenter,
                      colors: [_color(colorPresets[i].top), _color(colorPresets[i].bottom)],
                    ),
                  ),
                  onTap: () => _send(true, colorPresets[i].top, colorPresets[i].bottom),
                ),
            ],
          ),
          const SectionLabel('Your own'),
          SliderRow(
            key: const Key('color-top-hue'),
            label: 'Top colour',
            value: topHue,
            min: 0,
            max: 359,
            format: (v) => '$v°',
            onChanged: (v) {
              if (usable) setState(() => _topHue = v);
            },
            onChangeEnd: (v) {
              if (usable) _send(true, _fromHue(v), _fromHue(bottomHue));
            },
          ),
          SliderRow(
            key: const Key('color-bottom-hue'),
            label: 'Bottom colour',
            value: bottomHue,
            min: 0,
            max: 359,
            format: (v) => '$v°',
            onChanged: (v) {
              if (usable) setState(() => _bottomHue = v);
            },
            onChangeEnd: (v) {
              if (usable) _send(true, _fromHue(topHue), _fromHue(v));
            },
          ),
          const Text(
            'The colour applies to the face and the clock. Notifications, calls and the pairing code keep their own colours.',
            style: TextStyle(fontSize: 12, color: NixxaColors.text3, height: 1.4),
          ),
        ],
      ),
    );
  }

  Widget _tile({
    required Key key,
    required String name,
    required bool selected,
    required bool enabled,
    required BoxDecoration swatch,
    required VoidCallback onTap,
  }) {
    return Opacity(
      opacity: enabled ? 1 : 0.4,
      child: Material(
        key: key,
        color: selected ? NixxaColors.accentSoft : NixxaColors.surface,
        shape: RoundedRectangleBorder(
          borderRadius: BorderRadius.circular(10),
          side: BorderSide(color: selected ? NixxaColors.accentLine : NixxaColors.line),
        ),
        child: InkWell(
          borderRadius: BorderRadius.circular(10),
          onTap: enabled ? onTap : null,
          child: Semantics(
            selected: selected,
            button: true,
            enabled: enabled,
            label: name,
            child: Padding(
              padding: const EdgeInsets.all(8),
              child: Column(
                children: [
                  Expanded(
                    child: Container(
                      decoration: swatch.copyWith(borderRadius: BorderRadius.circular(6)),
                    ),
                  ),
                  const SizedBox(height: 6),
                  Text(
                    name,
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(
                      fontSize: 12,
                      fontWeight: selected ? FontWeight.w600 : FontWeight.w400,
                      color: selected ? NixxaColors.text : NixxaColors.text2,
                    ),
                  ),
                ],
              ),
            ),
          ),
        ),
      ),
    );
  }
}
