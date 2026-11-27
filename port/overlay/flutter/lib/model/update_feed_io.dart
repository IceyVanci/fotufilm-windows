// The releases feed behind the update strip, for a host with a network. It answers in text and
// says nothing on failure: no network, a host that does not answer within the timeout, a
// certificate this machine does not trust, a status other than 200. The caller treats null as
// "nothing to say", which is what a check that cannot reach GitHub should be.
import 'dart:async';
import 'dart:convert';
import 'dart:io';

/// The environment's override for testing: a URL, or a path to a file holding a feed's text, so a
/// build can be shown the strip without a repository to publish anything.
const _override = 'FOTUFILM_UPDATE_FEED';

/// Set to 1 to keep the editor off the network entirely.
const _optOut = 'FOTUFILM_NO_UPDATE_CHECK';

bool get updatesDisabled => Platform.environment[_optOut] == '1';

Future<String?> fetchFeed(String url, {Duration timeout = const Duration(seconds: 8)}) async {
  final overridden = Platform.environment[_override];
  if (overridden != null && overridden.isNotEmpty && !overridden.startsWith('http')) {
    try {
      return await File(overridden).readAsString();
    } catch (_) {
      return null;
    }
  }
  final target = overridden != null && overridden.isNotEmpty ? overridden : url;
  final client = HttpClient()..connectionTimeout = timeout;
  try {
    final request = await client.getUrl(Uri.parse(target)).timeout(timeout);
    request.headers.set(HttpHeaders.acceptHeader, 'application/vnd.github+json');
    request.headers.set(HttpHeaders.userAgentHeader, 'Fotufilm-Windows');
    final response = await request.close().timeout(timeout);
    if (response.statusCode != HttpStatus.ok) {
      await response.drain<void>();
      return null;
    }
    return await response.transform(utf8.decoder).join().timeout(timeout);
  } catch (_) {
    return null;
  } finally {
    client.close(force: true);
  }
}
