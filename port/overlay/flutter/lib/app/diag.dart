// The diagnostics build's log, which the runner keeps (windows/runner/diag.cpp): the engine's
// lines and this editor's own go to the same file. A release build compiles every call away.
export 'diag_stub.dart' if (dart.library.io) 'diag_io.dart';
