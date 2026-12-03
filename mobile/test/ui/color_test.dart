import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nixxa/link/fake_device_link.dart';
import 'package:nixxa/protocol/bunny.dart';
import 'package:nixxa/ui/color_screen.dart';

import 'harness.dart';

Future<void> openColour(WidgetTester tester) async {
  await goTab(tester, 'Device');
  await tester.ensureVisible(find.byKey(const Key('device-color')));
  await tester.tap(find.byKey(const Key('device-color')));
  await tester.pumpAndSettle();
}

void main() {
  testWidgets('the colour is read from the bunny on connect', (tester) async {
    final link = FakeDeviceLink(delay: Duration.zero, paired: true)
      ..colorCustom = true
      ..colorTop = colorPresets[1].top
      ..colorBottom = colorPresets[1].bottom;
    final h = await pumpApp(tester, link: link);
    expect(h.app.color!.custom, isTrue);
    expect(h.app.color!.top, colorPresets[1].top);
    await goTab(tester, 'Device');
    expect(find.text(colorPresets[1].name), findsOneWidget);
  });

  testWidgets('tapping a preset sends SET_COLOR; Automatic switches back', (tester) async {
    final h = await pumpApp(tester, paired: true);
    await openColour(tester);
    expect(tester.takeException(), isNull);

    await tester.tap(find.byKey(const Key('color-preset-3')));
    await tester.pumpAndSettle();
    expect(h.link.colorCustom, isTrue);
    expect(h.link.colorTop, colorPresets[3].top);
    expect(h.link.colorBottom, colorPresets[3].bottom);
    expect(h.link.requests.last.$1, BunnyOp.setColor);
    expect(h.app.color!.custom, isTrue);

    await tester.tap(find.byKey(const Key('color-auto')));
    await tester.pumpAndSettle();
    expect(h.link.colorCustom, isFalse);
    expect(h.app.color!.custom, isFalse);
  });

  testWidgets('a one-colour screen says so and sends nothing', (tester) async {
    final link = FakeDeviceLink(delay: Duration.zero, paired: true)..panel = 1;
    final h = await pumpApp(tester, link: link);
    await openColour(tester);
    expect(find.textContaining('one-colour screen'), findsOneWidget);
    final before = h.link.requests.length;
    await tester.tap(find.byKey(const Key('color-preset-0')));
    await tester.pumpAndSettle();
    expect(h.link.requests.length, before);
  });

  testWidgets('older firmware without the colour ops is explained', (tester) async {
    final link = FakeDeviceLink(delay: Duration.zero, paired: true)..colorOps = false;
    final h = await pumpApp(tester, link: link);
    expect(h.app.color, isNull);
    expect(h.app.refreshError, isNull);
    await openColour(tester);
    expect(find.textContaining('no colour support'), findsOneWidget);
  });

  testWidgets('offline, the screen asks to connect', (tester) async {
    final h = await pumpApp(tester, paired: true);
    h.link.simulateDisconnect();
    await tester.pumpAndSettle();
    await openColour(tester);
    expect(find.textContaining('not connected'), findsOneWidget);
  });
}
