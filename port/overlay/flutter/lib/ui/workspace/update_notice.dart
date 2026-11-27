// A thin strip under the toolbar when the repository has published a release this build does not
// have: the only thing the update check ever says. It is dismissible, it never takes the keyboard,
// and it is gone until the next published release.
import 'dart:async';

import 'package:flutter/widgets.dart';

import '../../app/host_window.dart';
import '../../model/settings.dart';
import '../../model/update_check.dart';
import '../theme/theme.dart';

class UpdateNotice extends StatefulWidget {
  const UpdateNotice({super.key, required this.settings});

  final AppSettings settings;

  @override
  State<UpdateNotice> createState() => _UpdateNoticeState();
}

class _UpdateNoticeState extends State<UpdateNotice> {
  late final UpdateCheck _check = UpdateCheck(widget.settings);

  @override
  void initState() {
    super.initState();
    _check.launch();
  }

  @override
  void dispose() {
    _check.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
        listenable: _check,
        builder: (context, _) {
          final release = _check.release;
          if (release == null) return const SizedBox.shrink();
          final palette = Palette.of(context);
          return Container(
            height: 28,
            padding: const EdgeInsets.only(left: 12),
            decoration: BoxDecoration(
              color: palette.accent.withValues(alpha: 0.12),
              border: Border(bottom: BorderSide(color: palette.border)),
            ),
            child: Row(children: [
              Expanded(
                child: Text(
                  '有新版本 ${release.name} 可用',
                  maxLines: 1,
                  overflow: TextOverflow.ellipsis,
                  style: TextStyle(fontSize: 12, color: palette.text),
                ),
              ),
              _StripButton(
                label: '查看',
                onPressed: () => unawaited(HostWindow.openUrl(release.page)),
              ),
              _StripButton(label: '忽略', onPressed: _check.ignore),
            ]),
          );
        },
      );
}

/// A label that acts on the strip; small, quiet, and only as wide as its word.
class _StripButton extends StatelessWidget {
  const _StripButton({required this.label, required this.onPressed});

  final String label;
  final VoidCallback onPressed;

  @override
  Widget build(BuildContext context) {
    final palette = Palette.of(context);
    return GestureDetector(
      behavior: HitTestBehavior.opaque,
      onTap: onPressed,
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: 10),
        child: Center(
          child: Text(label, style: TextStyle(fontSize: 12, color: palette.accent)),
        ),
      ),
    );
  }
}
