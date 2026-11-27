// Whether the repository has published a release this build does not have.
//
// The Mac app asks the engine: its update service reads a Sparkle-style feed, downloads the
// installer, checks its digest and opens it. A Windows build has no installer and no such feed, so
// that whole flow has nothing to talk to, and the engine reports no update capability. What this
// port can do instead is ask GitHub whether the repository has cut a newer release, and say so in
// a strip under the toolbar. It says nothing else: no dialog, no badge, no news when there is
// nothing to say, and silence when the network, the API or the repository is not there - a check
// that can fail visibly is worse than one that never runs.
import 'dart:async';
import 'dart:convert';

import 'package:flutter/foundation.dart';

import '../app/build_info.dart';
import 'settings.dart';
import 'update_feed_stub.dart' if (dart.library.io) 'update_feed_io.dart';

/// The port's own numbering: the upstream release, then the port's revision - 1.17.0-w5.
@immutable
class PortVersion implements Comparable<PortVersion> {
  const PortVersion(this.release, this.revision);

  /// The upstream release, "1.17.0".
  final String release;

  /// The port's revision of it, 5. Zero where a tag carries none.
  final int revision;

  static final _shape = RegExp(r'^v?(\d+)\.(\d+)\.(\d+)(?:-w(\d+))?$');

  /// Null for anything that is not a release tag of this shape.
  static PortVersion? parse(String text) {
    final parts = _shape.firstMatch(text.trim());
    if (parts == null) return null;
    return PortVersion(
        '${parts.group(1)}.${parts.group(2)}.${parts.group(3)}',
        int.parse(parts.group(4) ?? '0'));
  }

  static List<int> _numbers(String release) =>
      [for (final part in release.split('.')) int.parse(part)];

  @override
  int compareTo(PortVersion other) {
    final mine = _numbers(release);
    final theirs = _numbers(other.release);
    for (var index = 0; index < 3; index++) {
      final difference = mine[index] - theirs[index];
      if (difference != 0) return difference;
    }
    return revision - other.revision;
  }

  bool isNewerThan(PortVersion other) => compareTo(other) > 0;

  @override
  String toString() => revision == 0 ? release : '$release-w$revision';
}

/// A release the repository advertises.
@immutable
class UpdateRelease {
  const UpdateRelease({required this.tag, required this.version, required this.page});

  /// The release's tag, "v1.17.0-w6", which is what "Ignore" remembers.
  final String tag;

  /// The same tag as a version.
  final PortVersion version;

  /// The release's page, opened in the browser.
  final String page;

  String get name => version.toString();
}

/// Asks the repository at most once a day, and holds the answer the strip shows.
class UpdateCheck extends ChangeNotifier {
  UpdateCheck(this._settings);

  final AppSettings _settings;

  static const repository = 'IceyVanci/fotufilm-windows';
  static const _endpoint = 'https://api.github.com/repos/$repository/releases?per_page=10';

  static const _day = Duration(days: 1);
  static const _retry = Duration(hours: 6);
  static const _launchDelay = Duration(seconds: 3);

  /// The build's own version, stamped into build_info.dart by build.ps1.
  static final PortVersion? current = PortVersion.parse(kBuildPortVersion);

  /// Whether this build has a version to compare and a host that may go online.
  static bool get supported => current != null && !kIsWeb && !updatesDisabled;

  /// The release to offer, or null when there is nothing to say.
  UpdateRelease? _release;
  UpdateRelease? get release => _release;

  bool _running = false;
  Timer? _launchTimer;

  /// Starts the automatic check three seconds after the editor is up: late enough that the first
  /// frame is drawn, and never in the way of a launch.
  void launch() {
    if (!supported) return;
    _launchTimer?.cancel();
    _launchTimer = Timer(_launchDelay, () => unawaited(check()));
  }

  bool get _due {
    if (_settings.get('updateChecksAutomatically') == false) return false;
    final next = _settings.get<num>('updateNextCheck') ?? 0;
    return DateTime.now().millisecondsSinceEpoch >= next;
  }

  /// Asks the repository. A failure is not reported: the strip's absence is the answer.
  Future<void> check() async {
    if (!supported || _running || !_due) return;
    _running = true;
    try {
      final answer = await fetchFeed(_endpoint);
      // A failed attempt waits less than a successful one, so a machine that was offline when it
      // started is not left a day behind.
      final wait = answer == null ? _retry : _day;
      _settings.set('updateNextCheck', DateTime.now().add(wait).millisecondsSinceEpoch);
      if (answer == null) return;
      final found = newest(answer, after: current!);
      if (found == null) return;
      if (found.tag == _settings.get('updateSkipped')) return;
      _release = found;
      notifyListeners();
    } catch (_) {
      // A feed this build cannot read is a feed it does not have.
      _settings.set('updateNextCheck', DateTime.now().add(_retry).millisecondsSinceEpoch);
    } finally {
      _running = false;
    }
  }

  /// The newest published release this build does not have, or null.
  ///
  /// A draft is not published, and a release whose Windows executable has not finished uploading
  /// is not one to send anyone to, so both are passed over. Pre-releases follow the editor's own
  /// setting.
  UpdateRelease? newest(String body, {required PortVersion after}) {
    final listed = jsonDecode(body);
    if (listed is! List) return null;
    final prereleases = _settings.get('updatePrereleases') == true;
    UpdateRelease? newest;
    for (final entry in listed) {
      if (entry is! Map) continue;
      if (entry['draft'] == true) continue;
      if (entry['prerelease'] == true && !prereleases) continue;
      final tag = entry['tag_name'];
      final page = entry['html_url'];
      if (tag is! String || page is! String) continue;
      final assets = entry['assets'];
      if (assets is! List) continue;
      final published = assets.any((asset) =>
          asset is Map && asset['name'] is String && (asset['name'] as String).endsWith('-win64.exe'));
      if (!published) continue;
      final version = PortVersion.parse(tag);
      if (version == null || !version.isNewerThan(after)) continue;
      if (newest == null || version.isNewerThan(newest.version)) {
        newest = UpdateRelease(tag: tag, version: version, page: page);
      }
    }
    return newest;
  }

  /// "忽略": the strip goes away and this tag does not come back.
  void ignore() {
    final offer = _release;
    if (offer != null) _settings.set('updateSkipped', offer.tag);
    _release = null;
    notifyListeners();
  }

  @override
  void dispose() {
    _launchTimer?.cancel();
    super.dispose();
  }
}
