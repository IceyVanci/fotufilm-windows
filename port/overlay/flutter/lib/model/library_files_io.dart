// Library folders through dart:io: a folder's photos listed in one call off the UI isolate, and a
// photo renamed in its folder.
import 'dart:io';
import 'dart:isolate';

import 'package:file_selector/file_selector.dart';

import 'library_model.dart';

/// Android hands out a picked folder as a content URI, not a path dart:io can list, so the library
/// is the desktop's alone for now.
final libraryFilesAvailable = !Platform.isAndroid;

/// A folder chosen in the system's folder panel, or null when it was dismissed.
Future<String?> chooseFolder() => getDirectoryPath(confirmButtonText: '添加文件夹');

/// Nothing is held for a folder on the desktop.
Future<void> forgetFolder(String folder) async {}

/// The folder, inside a roll's, where a scan session keeps the frames of the pixel shift series
/// it merged. The library shows the merged pictures, not the frames each was made from.
const pixelShiftFramesFolder = 'Pixel Shift Frames';

/// Every file under `folder` the library shows, depth first, as [FileRow]s relative to it.
/// Hidden files and folders are left out, as are the frames of merged pixel shift series
/// ([pixelShiftFramesFolder]), and an entry that vanishes or cannot be read is skipped; a
/// folder that cannot be read at all throws. With `recursive` false, only the files directly
/// in `folder` (`listOpenedFolder`).
Future<List<FileRow>> listFolder(String folder, {bool recursive = true}) =>
    Isolate.run(() => _list(folder, recursive));

/// The last segment of a path, whichever separator the platform uses: `dart:io` answers
/// backslashes on Windows, so a literal '/' search would keep the whole absolute path.
String _parentOf(String path) {
  final cut = path.lastIndexOf(RegExp(r'[\\/]'));
  return cut < 0 ? '.' : path.substring(0, cut);
}

String _baseName(String path) {
  final cut = path.lastIndexOf(RegExp(r'[\\/]'));
  return cut < 0 ? path : path.substring(cut + 1);
}

List<FileRow> _list(String folder, bool recursive) {
  final root = Directory(folder);
  final rows = <FileRow>[];
  void walk(Directory directory, String prefix) {
    for (final entry in directory.listSync(followLinks: false)) {
      try {
        final name = _baseName(entry.path);
        if (name.isEmpty || name.startsWith('.')) continue;
        final path = prefix.isEmpty ? name : '$prefix/$name';
        // A link counts as what it points to, as the host's walk follows links to files.
        final type = entry is Link ? FileSystemEntity.typeSync(entry.path) : entry.statSync().type;
        if (type == FileSystemEntityType.directory) {
          // Links to folders are not followed, so a loop cannot trap the walk.
          if (recursive && entry is Directory && name != pixelShiftFramesFolder) {
            try {
              walk(entry, path);
            } on FileSystemException {
              // A subfolder that cannot be read is left out.
            }
          }
          continue;
        }
        if (type != FileSystemEntityType.file) continue;
        final dot = name.lastIndexOf('.');
        if (dot < 0 || !libraryExtensions.contains(name.substring(dot + 1).toLowerCase())) continue;
        final stat = FileStat.statSync(entry.path);
        if (stat.type == FileSystemEntityType.notFound) continue;
        rows.add((path, stat.size, stat.modified.millisecondsSinceEpoch));
      } on FileSystemException {
        // An entry that vanished or cannot be read (a broken link, a file removed between the
        // listing and the stat) is skipped; one unreadable file must not lose the whole folder.
        continue;
      }
    }
  }

  walk(root, '');
  return rows;
}

/// Renames the file at `path` to `name` in the same folder and answers its new path. Throws a
/// [FileSystemException] whose message says why not (LibraryFolders::Rename).
String renameFile(String path, String name) {
  final from = File(path);
  if (!from.existsSync()) throw const FileSystemException('该照片已不在其文件夹中。');
  final problem = fileNameProblem(name);
  if (problem != null) throw FileSystemException(problem);
  final to = '${_parentOf(path)}/$name';
  // A change of case only is the same file on a case-insensitive volume.
  if (FileSystemEntity.typeSync(to, followLinks: false) != FileSystemEntityType.notFound &&
      !FileSystemEntity.identicalSync(path, to)) {
    throw FileSystemException('已存在名为「$name」的文件。');
  }
  return from.renameSync(to).path;
}

bool isFolder(String path) => FileSystemEntity.isDirectorySync(path);

bool isFile(String path) => FileSystemEntity.isFileSync(path);

/// What went wrong with a file, in words for the library's notice.
String fileProblem(Object error) => error is FileSystemException ? error.message : '$error';

/// Why a folder could not be listed.
String folderProblem(String folder, Object error) => isFolder(folder)
    ? '无法读取该文件夹。'
    : '该文件夹已移动或删除。';
