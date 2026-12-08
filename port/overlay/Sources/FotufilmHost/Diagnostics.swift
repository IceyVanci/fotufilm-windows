#if FOTUFILM_DIAGNOSTICS
import Foundation

/// The diagnostics build's log, written by the runner (`diag.cpp`) and appended to here.
///
/// The engine does not write through `FileHandle.standardError`: a windowed process without a
/// console has no usable standard handle, and Foundation's write throws from inside a `try!` there,
/// which takes the app down. The log file itself is opened by path instead, the way the runner
/// opened it.
enum DiagnosticsLog {
    private static let lock = NSLock()

    private static let handle: FileHandle? = {
        let environment = ProcessInfo.processInfo.environment
        let directory: String?
        if let configured = environment["FOTUFILM_DIAG_DIR"], !configured.isEmpty {
            directory = configured
        } else if let local = environment["LOCALAPPDATA"], !local.isEmpty {
            directory = local + "\\Fotufilm\\logs"
        } else {
            directory = nil
        }
        guard let directory else { return nil }
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyy-MM-dd"
        let path = directory + "\\fotufilm-" + formatter.string(from: Date()) + ".log"
        guard let file = FileHandle(forWritingAtPath: path) else { return nil }
        file.seekToEndOfFile()
        return file
    }()

    /// One line of the log, if it could be opened.
    static func write(_ line: String) {
        guard let handle else { return }
        lock.lock()
        defer { lock.unlock() }
        try? handle.write(contentsOf: Data((line + "\n").utf8))
    }
}
#endif
