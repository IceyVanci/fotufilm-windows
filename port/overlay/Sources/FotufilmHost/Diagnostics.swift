#if FOTUFILM_DIAGNOSTICS
import Foundation
#if os(Windows)
// Appends use CreateFileW with FILE_APPEND_DATA, WriteFile and CloseHandle.
import WinSDK
#endif

/// The diagnostics build's log, written by the runner (`diag.cpp`) and appended to here.
///
/// The engine does not write through `FileHandle.standardError`: a windowed process without a
/// console has no usable standard handle, and Foundation's write throws from inside a `try!` there,
/// which takes the app down. The log file itself is opened by path instead, the way the runner
/// opened it.
///
/// Every line goes to the end of the file: the runner, the C runtime and the engine all append to
/// the same log, so a handle that seeks once and then writes from its own cursor would overwrite
/// whatever another writer appended since that seek.
enum DiagnosticsLog {
    private static let lock = NSLock()

    /// The log the runner opened for this run, or nil when diagnostics are off or no directory is
    /// known. Resolved once, so every line goes to the file the runner named for the day it
    /// started.
    private static let path: String? = {
        let environment = ProcessInfo.processInfo.environment
        // The runner keeps no log when FOTUFILM_DIAG=0; do not open (or create) one either.
        if environment["FOTUFILM_DIAG"] == "0" {
            return nil
        }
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
        let separator = directory.hasSuffix("\\") || directory.hasSuffix("/") ? "" : "\\"
        return directory + separator + "fotufilm-" + formatter.string(from: Date()) + ".log"
    }()

    /// One line of the log, if it could be opened.
    static func write(_ line: String) {
        guard let path else { return }
        let text = line.hasSuffix("\n") ? line : line + "\n"
        let data = Data(text.utf8)
        lock.lock()
        defer { lock.unlock() }
        #if os(Windows)
        // Open the runner's file for append, write at the file's end and close again: the file's
        // own append path places every write at EOF, and no handle of ours holds the file open or
        // keeps a cursor that other writers move without us.
        let widePath = Array(path.utf16) + [0]
        let file = widePath.withUnsafeBufferPointer { buffer -> HANDLE? in
            guard let base = buffer.baseAddress else { return nil }
            return CreateFileW(base, DWORD(FILE_APPEND_DATA),
                               DWORD(FILE_SHARE_READ) | DWORD(FILE_SHARE_WRITE)
                                   | DWORD(FILE_SHARE_DELETE),
                               nil, DWORD(OPEN_ALWAYS), DWORD(FILE_ATTRIBUTE_NORMAL), nil)
        }
        guard let file, file != UnsafeMutableRawPointer(bitPattern: -1) else { return }
        defer { _ = CloseHandle(file) }
        data.withUnsafeBytes { bytes in
            guard let base = bytes.baseAddress else { return }
            var written: DWORD = 0
            _ = WriteFile(file, base, DWORD(bytes.count), &written, nil)
        }
        #else
        // Elsewhere FileHandle has no append mode: take the lock and seek to the end immediately
        // before writing, so no other writer's output can be overwritten from a stale cursor.
        guard let handle = FileHandle(forWritingAtPath: path) else { return }
        defer { try? handle.close() }
        handle.seekToEndOfFile()
        try? handle.write(contentsOf: data)
        #endif
    }
}
#endif
