/// The editor on the web has no repository to ask: there is no release to compare against, so the
/// check does nothing and the strip never appears.
Future<String?> fetchFeed(String url, {Duration timeout = const Duration(seconds: 8)}) async => null;

/// Whether this host asked not to be checked: never, where there is no check to begin with.
bool get updatesDisabled => false;
