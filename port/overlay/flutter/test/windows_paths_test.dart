import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:fotufilm_flutter/model/library_files.dart';
import 'package:fotufilm_flutter/model/library_model.dart';
import 'package:fotufilm_flutter/model/photo_strip.dart';

void main() {
  test('paths with either separator name the same places', () {
    expect(pathName(r'C:\Photos\a.NEF'), 'a.NEF');
    expect(pathName('C:/Photos/a.NEF'), 'a.NEF');
    expect(StripItem(r'C:\Photos\a.NEF').name, 'a.NEF');
    expect(pathFolder(r'C:\Photos\a.NEF'), r'C:\Photos');
    expect(pathFolder('D:/a.jpg'), 'D:/');
    expect(pathFolder(r'D:\a.jpg'), r'D:\');
    expect(pathFolder('a.jpg'), '');
    expect(PhotoStripModel.folderOf(r'C:\Photos\a.NEF'), 'c:/photos/');
    expect(PhotoStripModel.folderOf('c:/photos/b.NEF'), 'c:/photos/');
    expect(PhotoStripModel.folderOf('/Photos/a.NEF'), '/Photos/');
    expect(PhotoStripModel.folderOf('/photos/b.NEF'), '/photos/');
  });

  test('a file inside a folder, including a drive root', () {
    expect(pathInside(r'D:\', r'D:\a.jpg'), 'a.jpg');
    expect(pathInside('D:/', 'd:/a.jpg'), 'a.jpg');
    expect(pathInside(r'C:\Photos', 'c:/photos/sub/a.NEF'), 'sub/a.NEF');
    expect(pathInside('/root', '/root/a.jpg'), 'a.jpg');
    expect(pathInside('/Root', '/root/a.jpg'), isNull);
    expect(pathUnder(r'C:\Photos', r'C:\Photos\a.NEF'), isTrue);
    expect(pathUnder(r'C:\Photos', r'C:\Photos2\a.NEF'), isFalse);
    expect(pathInside(r'C:\', r'C:\'), isNull);
    expect(samePath(r'C:\Photos\a.NEF', 'c:/photos/A.nef'), isTrue);
    expect(samePath('/Photos/a.NEF', '/photos/A.nef'), isFalse);
  });

  test('joining and storing folder paths', () {
    expect(pathJoin(r'C:\Photos', 'sub/a.jpg'), r'C:\Photos\sub\a.jpg');
    expect(pathJoin(r'C:\', 'a.jpg'), r'C:\a.jpg');
    expect(pathJoin('/r', 'sub/a.jpg'), '/r/sub/a.jpg');
    expect(LibraryPhoto(folderId: 'f', root: r'D:\', path: 'a.jpg', size: 1, modified: 0).file,
        r'D:\a.jpg');
    expect(LibraryPhoto(folderId: 'f', root: r'D:\', path: 'sub/a.jpg', size: 1, modified: 0).file,
        r'D:\sub\a.jpg');
    expect(libraryFolderPath(r'C:\Photos\'), 'C:/Photos');
    expect(libraryFolderPath(r'C:\'), 'C:/');
    expect(libraryFolderPath('C:/Photos'), 'C:/Photos');
    expect(libraryFolderPath('D:'), 'D:');
    expect(folderItems(r'C:\Photos\b.NEF', [('a.NEF', 1, 0), ('b.NEF', 1, 0)]),
        [r'C:\Photos\a.NEF', r'C:\Photos\b.NEF']);
    expect(folderItems('C:/Photos/b.NEF', [('a.NEF', 1, 0), ('b.NEF', 1, 0)]),
        ['C:/Photos/a.NEF', 'C:/Photos/b.NEF']);
    expect(folderItems(r'C:\Photos\z.NEF', [('a.NEF', 1, 0)]), [r'C:\Photos\z.NEF']);
  });

  test('names Windows cannot hold are refused, a double dot inside a name is fine', () {
    expect(fileNameProblem('a..b.png'), isNull);
    expect(fileNameProblem('ok.png'), isNull);
    expect(fileNameProblem('connie.jpg'), isNull);
    for (final bad in [
      '', '.hidden.png', 'a/b.png', r'a\b.png', 'a<b.png', 'a>b.png', 'a"b.png', 'a|b.png',
      'a?b.png', 'a*b.png', 'a:b.png', 'trailing.', 'trailing ',
      'CON', 'con.txt', 'PRN.raw', 'aux', 'NUL.jpg', 'COM1', 'com9.nef', 'LPT1', 'lpt9.png',
    ]) {
      expect(fileNameProblem(bad), isNotNull, reason: bad);
    }
    expect(fileNameProblem('a' * 255), isNull);
    expect(fileNameProblem('a' * 256), isNotNull);
  });

  test('a folder lists its photos in place on Windows paths', () async {
    final dir = Directory.systemTemp.createTempSync('library-path-test');
    addTearDown(() => dir.deleteSync(recursive: true));
    File('${dir.path}/a.png')..createSync()..writeAsStringSync('x');
    File('${dir.path}/b.png')..createSync()..writeAsStringSync('x');
    final rows = await listFolder(dir.path);
    expect({for (final r in rows) r.$1}, {'a.png', 'b.png'});
    final renamed = renameFile('${dir.path}/a.png', 'e.png');
    expect(renamed, '${dir.path}/e.png');
    for (final bad in ['bad<name.png', 'CON', 'aux.txt', 'trail. ', 'a:b.png']) {
      expect(() => renameFile(renamed, bad), throwsA(isA<FileSystemException>()), reason: bad);
    }
    expect(renameFile(renamed, 'a..b.png'), '${dir.path}/a..b.png');
  });
}
