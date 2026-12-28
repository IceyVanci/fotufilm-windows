// The photo library's photos and the rules over them, without state or files: which files a folder
// shows, their order, the filters, the subfolder tree, selection and keyboard steps, and what
// opening a photo brings into the strip (web/src/media-types.js).
import 'catalogue.dart';

/// Camera RAW extensions (media-types.js `RAW_EXTENSIONS`).
const rawExtensions = [
  'dng', 'cr2', 'cr3', 'crw', 'nef', 'nrw', 'arw', 'srf', 'sr2', 'raf', 'orf', 'ori', 'rw2', //
  'raw', 'rwl', 'pef', 'ptx', 'srw', '3fr', 'fff', 'iiq', 'kdc', 'dcr', 'mrw', 'mos', 'erf',
  'mef', 'mdc', 'x3f',
];
const _imageExtensions = [
  'jpg', 'jpeg', 'png', 'webp', 'avif', 'gif', 'bmp', 'heic', 'heif', 'tif', 'tiff', 'exr', //
];
const _videoExtensions = ['mp4', 'mov', 'm4v', 'webm', 'mkv'];

/// Every extension a library folder shows, chosen by name alone (`LIBRARY_EXTENSIONS`).
const libraryExtensions = {...rawExtensions, ..._imageExtensions, ..._videoExtensions};

/// 'raw', 'image', 'video', or null for a file the library leaves out (`libraryMediaKind`).
String? libraryMediaKind(String name) {
  final extension = name.split('.').last.toLowerCase();
  if (rawExtensions.contains(extension)) return 'raw';
  if (_imageExtensions.contains(extension)) return 'image';
  if (_videoExtensions.contains(extension)) return 'video';
  return null;
}

/// A file as a folder lists it: its path inside the folder, size in bytes and modification time
/// in milliseconds.
typedef FileRow = (String path, int size, int modified);

/// A photo in a library folder.
/// The last segment of a path, whichever separator it uses: a library row's path is relative and
/// joined with '/', while a picked folder's is whatever the platform prints.
String pathName(String path) {
  final cut = path.lastIndexOf(RegExp(r'[\\/]'));
  return cut < 0 ? path : path.substring(cut + 1);
}

/// A path with one separator, for comparing one path against another: a folder's is whatever the
/// platform printed, while a photo's inside it is joined with '/'.
String pathSlashed(String path) => path.replaceAll('\\', '/');

/// Whether a path is written in Windows form: a drive letter, a UNC share, or backslashes.
/// Such paths compare without case on Windows; POSIX-style paths stay case-sensitive.
bool isWindowsPath(String path) =>
    RegExp(r'^[A-Za-z]:').hasMatch(path) ||
    path.startsWith(r'\\') ||
    path.startsWith('//') ||
    (path.contains('\\') && !path.startsWith('/'));

/// Whether two spellings name the same path (separators, and case on Windows).
bool samePath(String a, String b) {
  final one = pathSlashed(a), two = pathSlashed(b);
  return isWindowsPath(one) || isWindowsPath(two)
      ? one.toLowerCase() == two.toLowerCase()
      : one == two;
}

/// The folder holding [path], without a trailing separator, or '' when it has none.
/// Use [pathFolder] where the folder must be opened: this loses a drive root's separator.
String pathParent(String path) {
  final cut = path.lastIndexOf(RegExp(r'[\\/]'));
  return cut < 0 ? '' : path.substring(0, cut);
}

/// The folder holding [path] as something that can be opened: "C:\\" keeps its separator at a
/// drive root, "/" at a filesystem root, and a bare name has no folder ('').
String pathFolder(String path) {
  final cut = path.lastIndexOf(RegExp(r'[\\/]'));
  if (cut < 0) return '';
  if (cut == 0) return path.substring(0, 1);
  final parent = path.substring(0, cut);
  return RegExp(r'^[A-Za-z]:$').hasMatch(parent) ? path.substring(0, cut + 1) : parent;
}

/// A folder key for comparing which folder a path belongs to: separators unified, the trailing
/// separator kept, and lower-cased for Windows paths so C:\Photos and c:/photos match.
String pathFolderKey(String path) {
  final slashed = pathSlashed(path);
  final cut = slashed.lastIndexOf('/');
  if (cut < 0) return '';
  final folder = slashed.substring(0, cut + 1);
  return isWindowsPath(slashed) ? folder.toLowerCase() : folder;
}

/// [root] as a prefix for the files inside it, ending in one separator ("D:/", "C:/Photos/").
String pathHome(String root) {
  final home = pathSlashed(root);
  if (home.isEmpty) return '';
  return home.endsWith('/') ? home : '$home/';
}

/// The path of [file] inside [root], with '/' separators, or null when it is not in that folder.
/// A Windows folder matches regardless of case; a POSIX folder stays case-sensitive.
String? pathInside(String root, String file) {
  final home = pathHome(root), target = pathSlashed(file);
  if (home.isEmpty || target.length <= home.length) return null;
  final inRoot = isWindowsPath(home)
      ? target.toLowerCase().startsWith(home.toLowerCase())
      : target.startsWith(home);
  return inRoot ? target.substring(home.length) : null;
}

/// Whether [file] is inside [root].
bool pathUnder(String root, String file) => pathInside(root, file) != null;

/// Joins a folder and a relative path, keeping the separator style the folder was written in and
/// never doubling a separator at a drive or filesystem root.
String pathJoin(String root, String relative) {
  if (root.isEmpty) return relative;
  // Keep the folder's own separator style: a path picked with backslashes stays all
  // backslashes, while one already written with '/' (a stored library folder) stays '/'.
  final windows = root.contains('\\') && !root.contains('/');
  final sep = windows ? '\\' : '/';
  final rel = windows ? relative.replaceAll('/', '\\') : relative;
  if (root.endsWith('/') || root.endsWith('\\')) return '$root$rel';
  return '$root$sep$rel';
}

/// A folder path in one spelling for storing and comparing: Windows separators become '/', a
/// trailing separator is dropped, and a drive root keeps its slash ("D:/" not "D:").
String libraryFolderPath(String path) {
  final trailing = path.length > 1 && RegExp(r'[\\/]$').hasMatch(path);
  var normal = isWindowsPath(path) ? pathSlashed(path) : path;
  if (trailing) {
    final trimmed = normal.substring(0, normal.length - 1);
    // A drive root keeps its separator: "C:" alone names the current folder on C:.
    normal = RegExp(r'^[A-Za-z]:$').hasMatch(trimmed) ? '$trimmed/' : trimmed;
  }
  return normal;
}

class LibraryPhoto {
  LibraryPhoto({
    required this.folderId,
    required this.root,
    required this.path,
    required this.size,
    required this.modified,
    this.negative = false,
  })  : name = pathName(path),
        key = photoKey(folderId, path) {
    // "Photo.jpg" before "Photo 2.jpg", and a raw beside its JPEG.
    final dot = name.lastIndexOf('.');
    final stem = dot > 0 ? name.substring(0, dot) : name;
    final extension = dot > 0 ? name.substring(dot + 1) : '';
    order = [stem, extension, path].map(naturalKey).join('\u0000');
    kind = libraryMediaKind(name);
  }

  final String folderId;

  /// The library folder's absolute path; the file is at [file].
  final String root;
  final String path, name, key;
  final int size, modified;

  /// A scanned negative, in a folder of them.
  final bool negative;
  late final String order;
  late final String? kind;

  String get file => pathJoin(root, path);

  /// The directory it sits in within its folder: '' at the folder's top (`photoDirectory`).
  String get directory => pathParent(path);

  LibraryPhoto withNegative(bool value) => LibraryPhoto(
      folderId: folderId, root: root, path: path, size: size, modified: modified, negative: value);
}

String photoKey(String folderId, String path) => '$folderId/$path';

/// Natural, case-insensitive order ("IMG_9" before "IMG_10"), computed once per photo so sorting
/// compares plain strings.
String naturalKey(String text) =>
    text.toLowerCase().replaceAllMapped(RegExp(r'\d+'), (m) => m[0]!.padLeft(12, '0'));

/// The grid's orders (`LIBRARY_SORTS`).
const librarySorts = [
  ('name', '名称'),
  ('newest', '最新优先'),
  ('oldest', '最早优先'),
  ('rating', '评分'),
];

/// The rating filter's choices.
const libraryRatings = [
  (0, '任意星级'),
  (1, '★ 及以上'),
  (2, '★★ 及以上'),
  (3, '★★★ 及以上'),
  (4, '★★★★ 及以上'),
  (5, '★★★★★'),
];

/// Per-photo records, by key: `rating`, and `edit` where an edit is kept.
typedef LibraryRecords = Map<String, Json>;

int ratingOf(LibraryRecords records, String key) =>
    (records[key]?['rating'] as num?)?.toInt() ?? 0;

int _compare(String a, String b) => a.compareTo(b);
int _byName(LibraryPhoto a, LibraryPhoto b) =>
    _compare(a.order, b.order) != 0 ? _compare(a.order, b.order) : _compare(a.key, b.key);

/// Folders' photo lists merged in the chosen order (`sortedPhotos`).
List<LibraryPhoto> sortedPhotos(
    Iterable<List<LibraryPhoto>> lists, LibraryRecords records, String sort) {
  int Function(LibraryPhoto, LibraryPhoto) by = switch (sort) {
    'newest' => (a, b) => b.modified != a.modified ? b.modified.compareTo(a.modified) : _byName(a, b),
    'oldest' => (a, b) => a.modified != b.modified ? a.modified.compareTo(b.modified) : _byName(a, b),
    'rating' => (a, b) {
        final r = ratingOf(records, b.key) - ratingOf(records, a.key);
        return r != 0 ? r : _byName(a, b);
      },
    _ => _byName,
  };
  return [for (final list in lists) ...list]..sort(by);
}

/// The filters over the grid (`filteredPhotos`). `path` narrows a folder to one of its
/// subfolders and everything below it.
List<LibraryPhoto> filteredPhotos(
  List<LibraryPhoto> photos,
  LibraryRecords records, {
  String path = '',
  String search = '',
  int minRating = 0,
  bool editedOnly = false,
}) {
  final query = search.trim().toLowerCase();
  final prefix = path.isEmpty ? '' : '$path/';
  if (prefix.isEmpty && query.isEmpty && minRating == 0 && !editedOnly) return photos;
  return [
    for (final photo in photos)
      if ((prefix.isEmpty || photo.path.startsWith(prefix)) &&
          (query.isEmpty || photo.path.toLowerCase().contains(query)) &&
          ratingOf(records, photo.key) >= minRating &&
          (!editedOnly || records[photo.key]?['edit'] != null))
        photo,
  ];
}

/// A folder in a library folder's tree: its name, path, how many photos it and its subfolders
/// hold, and the subfolders that hold photos.
class FolderNode {
  FolderNode(this.name, this.path);
  final String name, path;
  int count = 0;
  final List<FolderNode> children = [];
}

/// A folder's subfolders that hold photos, by path; the root is '' (`folderTree`).
Map<String, FolderNode> folderTree(List<LibraryPhoto> photos) {
  final root = FolderNode('', '')..count = photos.length;
  final tree = {'': root};
  for (final photo in photos) {
    var parent = root;
    for (var end = photo.path.indexOf('/'); end >= 0; end = photo.path.indexOf('/', end + 1)) {
      final path = photo.path.substring(0, end);
      final node = tree.putIfAbsent(path, () {
        final node = FolderNode(path.substring(parent.path.isEmpty ? 0 : parent.path.length + 1), path);
        parent.children.add(node);
        return node;
      });
      node.count++;
      parent = node;
    }
  }
  for (final node in tree.values) {
    node.children.sort((a, b) => naturalKey(a.name).compareTo(naturalKey(b.name)));
  }
  return tree;
}

/// The grid's chosen photos, and where the next Shift range starts.
class LibrarySelection {
  const LibrarySelection([this.selected = const {}, this.anchor]);
  final Set<String> selected;
  final String? anchor;
}

/// Click, Shift-click and Command-click over the visible order (`nextSelection`).
LibrarySelection nextSelection(List<LibraryPhoto> photos, LibrarySelection current, String key,
    {bool range = false, bool toggle = false}) {
  if (range && current.anchor != null) {
    final keys = [for (final p in photos) p.key];
    final from = keys.indexOf(current.anchor!), to = keys.indexOf(key);
    if (from >= 0 && to >= 0) {
      final span = keys.sublist(from < to ? from : to, (from < to ? to : from) + 1);
      return LibrarySelection(toggle ? {...current.selected, ...span} : span.toSet(), current.anchor);
    }
  }
  if (toggle) {
    final next = {...current.selected};
    if (!next.remove(key)) next.add(key);
    return LibrarySelection(next, key);
  }
  return LibrarySelection({key}, key);
}

/// Arrow keys move by one tile or one row of the wrapped grid (`steppedKey`).
String? steppedKey(List<LibraryPhoto> photos, String? key, int step) {
  if (photos.isEmpty) return null;
  final index = photos.indexWhere((p) => p.key == key);
  if (index < 0) return photos.first.key;
  return photos[(index + step).clamp(0, photos.length - 1)].key;
}

/// What a context menu acts on: the selection when the photo is in it, else the photo alone.
List<LibraryPhoto> menuTargets(List<LibraryPhoto> photos, Set<String> selected, String key) =>
    selected.contains(key)
        ? [for (final p in photos) if (selected.contains(p.key)) p]
        : [for (final p in photos) if (p.key == key) p];

/// What opening `list` brings into the strip, and the photo shown first (`openedPhotos`). One
/// photo opens with its roll: the photos of its directory, not of subfolders below. Several
/// chosen photos open as chosen.
(List<LibraryPhoto>, String?) openedPhotos(List<LibraryPhoto> list, List<LibraryPhoto> folder,
    LibraryRecords records, String sort) {
  if (list.length != 1) return (list, list.firstOrNull?.key);
  final photo = list.single;
  final roll = [for (final p in folder) if (p.directory == photo.directory) p];
  if (!roll.any((p) => p.key == photo.key)) return (list, photo.key);
  return (sortedPhotos([roll], records, sort), photo.key);
}

/// Whether Windows would read [name] as one of its device names ("CON", "aux.txt", "COM1").
bool _reservedWindowsName(String name) {
  final stem = name.split('.').first.trimRight().toLowerCase();
  if (RegExp(r'^(con|prn|aux|nul|com[1-9]|lpt[1-9])$').hasMatch(stem)) return true;
  return false;
}

/// Why [name] cannot be a photo's file name on Windows, or null when it can. Renaming and
/// creating a library name share this rule (a rename must not write a name Windows cannot hold).
String? fileNameProblem(String name) {
  if (name.isEmpty) return '请输入名称。';
  if (name == '.' || name == '..') return 'A name can’t be “.” or “..”.';
  if (RegExp(r'[/\\]').hasMatch(name)) return 'A name can’t contain “/” or “\\”.';
  if (name.startsWith('.')) return '以点开头的名称会被隐藏。';
  if (name.length > 255) return 'A name can’t be longer than 255 characters.';
  if (RegExp(r'[<>:"|?*\x00-\x1f]').hasMatch(name)) {
    return 'A name can’t contain < > : " | ? * or control characters.';
  }
  if (name.endsWith('.') || name.endsWith(' ')) return 'A name can’t end with a dot or a space.';
  if (_reservedWindowsName(name)) return 'That name is reserved by Windows.';
  return null;
}

/// A name the folder can hold and the library will list.
String? nameProblem(String name) => fileNameProblem(name);

/// The strip's files for `path` among `rows`, its folder's files, in the library's name order: the
/// folder's paths, or `path` alone when it is not among them.
List<String> folderItems(String path, List<FileRow> rows) {
  final folder = pathFolder(path), name = pathName(path);
  final entries = [
    for (final (file, size, modified) in rows)
      LibraryPhoto(folderId: 'opened', root: folder, path: file, size: size, modified: modified),
  ];
  if (!entries.any((e) => e.path == name)) return [path];
  return [for (final e in sortedPhotos([entries], const {}, 'name')) e.file];
}

/// Where a photo came from, for the strip's caption, with a home folder written as "~" and a
/// browser's library folder by its name alone (library_files_web.dart).
String stripPath(String path) => path
    .replaceFirst(RegExp(r'^/(?:Users|home)/[^/]+(?=/)'), '~')
    .replaceFirst(RegExp(r'^/folders/[^/]+/'), '');
