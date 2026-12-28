// The diagnostics build's log, written by the runner (windows/runner/diag.cpp) and appended to
// from here, as the engine appends its own lines (FotufilmHost/Diagnostics.swift).
//
// Written by path rather than through stdout: a windowed process has no console, and what it
// prints reaches no file. A release build never calls this: kBuildDiagnostics is a constant, and
// the call is compiled out with the lines that would be built for it.
import 'dart:io';

import 'build_info.dart';

/// Where the runner put today's log, or null when it keeps none.
String? _logPath() {
  final environment = Platform.environment;
  // The runner skips its log when FOTUFILM_DIAG=0; do not create or append to one either.
  if (environment['FOTUFILM_DIAG'] == '0') return null;
  final configured = environment['FOTUFILM_DIAG_DIR'];
  final String? directory;
  if (configured != null && configured.isNotEmpty) {
    directory = configured;
  } else {
    final local = environment['LOCALAPPDATA'];
    directory = local == null || local.isEmpty ? null : '$local\\Fotufilm\\logs';
  }
  if (directory == null) return null;
  final now = DateTime.now();
  String two(int value) => value.toString().padLeft(2, '0');
  final separator = directory.endsWith('\\') || directory.endsWith('/') ? '' : '\\';
  return '$directory${separator}fotufilm-${now.year}-${two(now.month)}-${two(now.day)}.log';
}

/// One line of the log, if this build keeps one and the file could be opened.
void diagLog(String line) {
  if (!kBuildDiagnostics) return;
  final path = _logPath();
  if (path == null) return;
  try {
    File(path).writeAsStringSync('$line\n', mode: FileMode.append, flush: true);
  } catch (_) {
    // A log line is a convenience; the editor goes on without it.
  }
}
