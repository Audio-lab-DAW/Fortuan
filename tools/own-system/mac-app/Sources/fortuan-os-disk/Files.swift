// Puts the files the Mac starts Fortuan OS from (Fortuan-OS-MacBook.zip) into the part FORTUANMAC: plain files in a part that was
// just made, through macOS. fortuan/first.txt, which names the part Fortuan OS moves into, comes last: without it nothing starts.
import DiskPlan
import Foundation

struct Files {
  let folder: String
  func remove() { try? FileManager.default.removeItem(atPath: folder) }
}

func did(_ program: String, _ args: [String]) -> Bool { ask(program, args) != nil }

/// Copies the download to a folder of root's own, proves it there and unpacks it, all before the disk is touched.
func unpacked(_ zip: URL, sha: String) throws -> Files {
  say("Checking the download", 0.03)
  let f = Files(folder: statusFolder + "/unpacked"), copy = f.folder + ".zip"
  f.remove(); try? FileManager.default.removeItem(atPath: copy); defer { try? FileManager.default.removeItem(atPath: copy) }
  do {
    guard sha.count == 64, did("/bin/cp", [zip.path, copy]), try checksum(of: URL(fileURLWithPath: copy)) == sha.lowercased() else { throw Reason("The download is damaged. Nothing was changed.") }
    guard did("/usr/bin/ditto", ["-x", "-k", "--norsrc", "--noextattr", "--noqtn", "--noacl", copy, f.folder]) else { throw Reason("The download cannot be unpacked. Nothing was changed.") }
    let all = FileManager.default.enumerator(at: URL(fileURLWithPath: f.folder), includingPropertiesForKeys: [.fileSizeKey, .isRegularFileKey, .isDirectoryKey])
    var size: Int64 = 0
    while let u = all?.nextObject() as? URL {
      let v = try u.resourceValues(forKeys: [.fileSizeKey, .isRegularFileKey, .isDirectoryKey])
      guard v.isRegularFile == true || v.isDirectory == true else { throw Reason("The download is not Fortuan OS. Nothing was changed.") }  // no links
      size += Int64(v.fileSize ?? 0)
    }
    // the Mac's own start program looks for this one; a zip without it, or too big a one, is not ours
    guard FileManager.default.fileExists(atPath: f.folder + "/EFI/BOOT/BOOTX64.EFI") else { throw Reason("The download is not Fortuan OS. Nothing was changed.") }
    guard size < startSize - startSize / 20 else { throw Reason("The download is too big. Nothing was changed.") }
    return f
  } catch { f.remove(); throw error }
}

/// Mounts the part and says where, only if what is there really is this part.
private func mounted(_ p: Part) throws -> String {
  for turn in 0..<10 {
    if turn > 0 { sleep(1) }
    guard did("/usr/sbin/diskutil", ["mount", p.id]), let d = ask("/usr/sbin/diskutil", ["info", "-plist", p.id]),
          let i = (try? PropertyListSerialization.propertyList(from: d, options: [], format: nil)) as? [String: Any],
          let at = i["MountPoint"] as? String, at.hasPrefix("/Volumes/"), i["VolumeName"] as? String == startName, i["DiskUUID"] as? String == p.uuid else { continue }
    var s = statfs()
    guard statfs(at, &s) == 0 else { continue }
    if withUnsafeBytes(of: &s.f_mntfromname, { String(decoding: $0.prefix(while: { $0 != 0 }), as: UTF8.self) }) == "/dev/" + p.id { return at }
  }
  throw Reason("macOS does not open the new part.")
}

func fill(_ start: Part, own: Part, with files: Files) throws {
  say("Copying Fortuan OS", 0.7)
  var at = try mounted(start)
  let first = "/fortuan/first.txt"
  try? FileManager.default.removeItem(atPath: at + first)
  guard did("/usr/bin/ditto", ["--norsrc", "--noextattr", "--noqtn", "--noacl", files.folder, at]) else { throw Reason("Copying stopped.") }
  // out and in again: what is compared then comes from the disk, not from memory
  sync()
  guard did("/usr/sbin/diskutil", ["unmount", start.id]) else { throw Reason("Something on the new part is open.") }
  say("Checking every file", 0.85)
  at = try mounted(start)
  for name in try FileManager.default.subpathsOfDirectory(atPath: files.folder) {
    let from = files.folder + "/" + name, to = at + "/" + name
    var folder: ObjCBool = false
    guard FileManager.default.fileExists(atPath: from, isDirectory: &folder) else { throw Reason("Checking stopped.") }
    if folder.boolValue { continue }
    guard FileManager.default.contentsEqual(atPath: from, andPath: to) else { throw Reason(stringLiteral: "\(name) was not written right.") }
  }
  try FileManager.default.createDirectory(atPath: at + "/fortuan", withIntermediateDirectories: true)
  try (own.uuid + "\n").write(toFile: at + first, atomically: false, encoding: .utf8)
  sync()
  for p in [start.id, own.id] { _ = did("/usr/sbin/diskutil", ["unmount", p]) }
  at = try mounted(start)
  guard try String(contentsOfFile: at + first, encoding: .utf8) == own.uuid + "\n" else { throw Reason("The last file was not written right.") }
  _ = did("/usr/sbin/diskutil", ["unmount", start.id])
}
