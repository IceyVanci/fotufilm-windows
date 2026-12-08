// Stamped by build.ps1 before every build. The checked-in values are what a bare checkout compiles.
const String kBuildPortVersion = '1.16.0-w1';
const String kBuildUpstreamVersion = '1.16';
const String kBuildDate = '2026-11-13';

// Whether this build keeps a diagnostics log (build.ps1 -Diagnostics). Every call site sits in a
// branch on this constant, so a release build compiles the log and its lines out.
const bool kBuildDiagnostics = false;
