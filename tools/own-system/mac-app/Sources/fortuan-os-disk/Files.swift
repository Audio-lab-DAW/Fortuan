// Puts the files the Mac starts Fortuan OS from (Fortuan-OS-MacBook.zip) into the part FORTUANMAC: plain files in a part that was
// just made, through macOS. fortuan/first.txt, which names the part Fortuan OS moves into, comes last: without it nothing moves in.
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

/// A folder that only root can enter.
private func privateRoom() throws -> String {
  let room = statusFolder + "/private"
  try? FileManager.default.createDirectory(atPath: room, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700, .ownerAccountID: 0])
  var st = stat()
  guard lstat(room, &st) == 0, st.st_mode & S_IFMT == S_IFDIR, st.st_uid == 0, st.st_mode & 0o077 == 0 else { throw Reason("Install the Fortuan OS app again.") }
  return room
}
/// Opens a part in a folder that only root can enter, so no other program can put a link or a file of its own in the way.
/// Fortuan's own part may be ExFAT when it was made by hand; it is only looked at then.
/// `force`: macOS may be made to let go of it; only once nobody else's files can be in it. `look`: nothing is written to it.
private func opened(_ p: Part, force: Bool, look: Bool = false) throws -> String {
  let at = try privateRoom() + "/" + p.id
  for turn in 0..<5 {
    guard shut(p, force: force) else { throw Reason(stringLiteral: "Something in the part \(p.name) is open. Close it and try again.") }
    // a copy that was cut off can leave a mark that keeps the part from being opened; this one is Fortuan's own
    if turn > 0 { sleep(1); if !look { _ = did("/sbin/fsck_msdos", ["-y", "/dev/r" + p.id]) } }
    // Apple's mount with the driver in the kernel. Not "diskutil mount": from macOS 13 on that takes a newer driver outside the
    // kernel, which gave up on a sound new part on GitHub's Mac (it reads the whole FAT first and stops after 20 seconds).
    guard mkdir(at, 0o700) == 0 || errno == EEXIST, did("/sbin/mount", ["-t", look && isExFAT(p) ? "exfat" : "msdos", "-o", (look ? "rdonly," : "") + "nobrowse,nosuid,nodev,noexec", "/dev/" + p.id, at]), places(p) == [at] else { continue }
    guard let d = ask("/usr/sbin/diskutil", ["info", "-plist", p.id]), let i = (try? PropertyListSerialization.propertyList(from: d, options: [], format: nil)) as? [String: Any],
          (i["VolumeName"] as? String)?.uppercased() == p.name.uppercased(), i["DiskUUID"] as? String == p.uuid else { throw Reason(stringLiteral: "The part \(p.name) is another one now.") }
    return at
  }
  throw Reason(stringLiteral: "macOS does not open the part \(p.name).")
}
private func isExFAT(_ p: Part) -> Bool {
  guard let d = ask("/usr/sbin/diskutil", ["info", "-plist", p.id]), let i = (try? PropertyListSerialization.propertyList(from: d, options: [], format: nil)) as? [String: Any] else { return false }
  return (i["FilesystemType"] as? String)?.lowercased() == "exfat"
}
/// Where the part is mounted now, asked from the kernel. macOS 13's own driver writes "msdos://disk0s4/NAME" where others write "/dev/disk0s4".
private func places(_ p: Part) -> [String] {
  var list: UnsafeMutablePointer<statfs>?
  let n = getmntinfo(&list, MNT_NOWAIT)
  func text<T>(_ t: T) -> String { withUnsafeBytes(of: t) { String(decoding: $0.prefix(while: { $0 != 0 }), as: UTF8.self) } }
  return (0..<Int(max(0, n))).compactMap { i in list.map { $0[i] } }.filter { let from = text($0.f_mntfromname); return from == "/dev/" + p.id || from.contains("://" + p.id + "/") }.map { text($0.f_mntonname) }
}
/// The kernel and diskutil both have to say that it is mounted nowhere: two drivers on one part would damage it.
func isShut(_ p: Part) -> Bool { places(p).isEmpty && !isMounted(p.id) }
/// By diskutil; when it does not answer, it counts as mounted.
func isMounted(_ id: String) -> Bool {
  guard let d = ask("/usr/sbin/diskutil", ["info", "-plist", id]), let i = (try? PropertyListSerialization.propertyList(from: d, options: [], format: nil)) as? [String: Any] else { return true }
  return !(i["MountPoint"] as? String ?? "").isEmpty
}
/// Spotlight or the Finder can hold a new part for a moment.
func shut(_ p: Part, force: Bool) -> Bool {
  sync()
  for turn in 0..<9 {
    if isShut(p) { return true }
    if turn > 0 { sleep(1) }
    _ = did("/usr/sbin/diskutil", ["unmount"] + (force && turn == 8 ? ["force"] : []) + [p.id])
  }
  return isShut(p)
}
/// The folder a part was opened in goes again. If the part was pulled away while files were copied, the rest of them lie in the
/// folder itself, on macOS's disk: they go too, but only when the folder is surely no part any more.
private func cleared(_ p: Part) {
  let room = statusFolder + "/private", at = room + "/" + p.id
  var a = stat(), b = stat()
  guard isShut(p), lstat(room, &a) == 0, lstat(at, &b) == 0, b.st_mode & S_IFMT == S_IFDIR, a.st_dev == b.st_dev else { return }
  try? FileManager.default.removeItem(atPath: at)
}

/// Files that somebody put into a part made for Fortuan OS; what macOS leaves in every part by itself does not count.
private func files(in p: Part) throws -> [String] { try files(at: opened(p, force: false, look: true)) }
private func files(at folder: String) throws -> [String] {
  let macs: Set = [".fseventsd", ".Spotlight-V100", ".Trashes", ".TemporaryItems", ".DS_Store", ".DocumentRevisions-V100", ".com.apple.timemachine.donotpresent", ".PKInstallSandboxManager", ".PKInstallSandboxManager-SystemSoftware"]
  return try FileManager.default.contentsOfDirectory(atPath: folder).filter { !macs.contains($0) && !$0.hasPrefix("._") }
}
/// What lies in the Trash of a part: .Trashes/501/...; macOS lets no program look into it without "Full Disk Access", not even
/// root, and makes that folder itself in every part it opens. So one that cannot be read counts as empty: it is only the Trash.
private func trash(at folder: String) -> [String] {
  let bin = folder + "/.Trashes"
  func isFolder(_ at: String) -> Bool { var f: ObjCBool = false; return FileManager.default.fileExists(atPath: at, isDirectory: &f) && f.boolValue }
  var there: [String] = []
  if isFolder(bin) {
    for user in (try? FileManager.default.contentsOfDirectory(atPath: bin)) ?? [] where isFolder(bin + "/" + user) {
      there += ((try? FileManager.default.contentsOfDirectory(atPath: bin + "/" + user)) ?? []).filter { $0 != ".DS_Store" && !$0.hasPrefix("._") }
    }
  }
  return there
}
/// Before a part made by hand is divided, which erases it: nothing may be in it, not even in its Trash.
func mustBeEmpty(_ p: Part) throws {
  var there: [String] = []
  defer {
    _ = shut(p, force: false); cleared(p)
    if !there.isEmpty { _ = did("/usr/sbin/diskutil", ["mount", p.id]) }  // back in the Finder, to move the files away
  }
  there = try files(in: p)
  if there.isEmpty {
    there = trash(at: statusFolder + "/private/" + p.id)
    if let one = there.first { throw Reason(stringLiteral: "The Trash holds files of the part \(p.name), such as \(one). Empty the Trash first. Nothing was changed.") }
  }
  if let one = there.first { throw Reason(stringLiteral: "There are files in the part \(p.name), such as \(one). Move them away first. Nothing was changed.") }
  guard shut(p, force: false) else { throw Reason(stringLiteral: "Something in the part \(p.name) is open. Close it and try again. Nothing was changed.") }
}

/// Before a part gets its format after a power cut: it must have none, or nothing may be in it. What was written down when it was
/// divided does not count here, since anything can have happened after that.
func mustBeBlank(_ p: Part) throws {
  guard shut(p, force: false), let b = firstBlock(p.id) else { throw Reason(stringLiteral: "The part \(p.id) cannot be looked at. Restart the Mac and try again. Nothing was changed.") }
  let i = ask("/usr/sbin/diskutil", ["info", "-plist", p.id]).flatMap { (try? PropertyListSerialization.propertyList(from: $0, options: [], format: nil)) as? [String: Any] }
  guard let info = i, info["DiskUUID"] as? String == p.uuid else { throw Reason(stringLiteral: "The part \(p.id) is another one now. Nothing was changed.") }
  let form = begins(b, size: p.size), type = info["FilesystemType"] as? String ?? ""
  print("the part \(p.id) begins: \(form), macOS calls it '\(type)', \(b.allSatisfy { $0 == 0 } ? "all zero" : "not all zero")")
  switch form {
  case .nothing where type.isEmpty: break
  case .rest, .nothing:
    // no longer whole, or macOS still remembers the format from before it was divided; but macOS may still open it, and then somebody can have put a file in
    let at = try privateRoom() + "/" + p.id
    defer { _ = shut(p, force: false); cleared(p) }
    guard mkdir(at, 0o700) == 0 || errno == EEXIST else { throw Reason("Install the Fortuan OS app again.") }
    if ["msdos", "exfat"].contains(where: { did("/sbin/mount", ["-t", $0, "-o", "rdonly,nobrowse,nosuid,nodev,noexec", "/dev/" + p.id, at]) }) || !isShut(p) { try mustBeEmpty(p) }
    // the Finder's own driver (from macOS 13 on outside the kernel) can open what the kernel's does not
    else if did("/usr/sbin/diskutil", ["mount", "readOnly", p.id]) || !isShut(p) {
      let m = ask("/usr/sbin/diskutil", ["info", "-plist", p.id]).flatMap { (try? PropertyListSerialization.propertyList(from: $0, options: [], format: nil)) as? [String: Any] }?["MountPoint"] as? String ?? ""
      guard !m.isEmpty, let there = try? files(at: m) + trash(at: m) else { throw Reason(stringLiteral: "The part \(p.id) cannot be looked at. If nothing in it is needed, erase it in Disk Utility as MS-DOS (FAT). Nothing was changed.") }
      if let one = there.first { throw Reason(stringLiteral: "There are files in the part \(p.id), such as \(one). Move them away first. Nothing was changed.") }
      guard shut(p, force: false) else { throw Reason(stringLiteral: "Something in the part \(p.id) is open. Close it and try again. Nothing was changed.") }
    }
  case .format: try mustBeEmpty(p)  // stops when it does not open
  }
}

/// Before anything is written into a part: its format has to be there and fit it. The beginning of an older, larger part would
/// take files too, and lose them behind the end of this one. macOS may not let the first block be read; `mustFit` needs no leave.
func mustBeWhole(_ parts: Part...) throws {
  for p in parts { if let b = firstBlock(p.id), begins(b, size: p.size) != .format { throw notFinished(p) } }
}
private func mustFit(_ p: Part, at folder: String) throws {
  var f = statfs()
  guard statfs(folder, &f) == 0, Int64(f.f_blocks) * Int64(f.f_bsize) <= p.size else { throw notFinished(p) }
}
private func notFinished(_ p: Part) -> Reason { Reason(stringLiteral: "The part \(p.name) is not finished. Restart the Mac and open Fortuan OS again.") }

func fill(_ start: Part, own: Part, with new: Files) throws {
  try mustBeWhole(start, own)
  var show = false, mineNow = false  // mineNow: the small part has been opened, so only our files are in it
  defer {
    _ = shut(start, force: mineNow); _ = shut(own, force: false); cleared(start); cleared(own)
    if show { _ = did("/usr/sbin/diskutil", ["mount", own.id]) }  // back in the Finder, to move the files away
  }

  // Fortuan OS moves in only where nothing is
  let home = try opened(own, force: false, look: true)
  try mustFit(own, at: home)
  let there = try files(at: home)
  guard there.isEmpty else { show = true; throw Reason(stringLiteral: "There are files in the part \(own.name), such as \(there[0]). Move them away first.") }

  say("Copying Fortuan OS", 0.7)
  var at = try opened(start, force: false)
  try mustFit(start, at: at)
  mineNow = true
  let first = "/fortuan/first.txt"
  unlink(at + first)
  guard did("/usr/bin/ditto", ["--norsrc", "--noextattr", "--noqtn", "--noacl", new.folder, at]), places(start) == [at] else { throw Reason("Copying stopped.") }
  // out and in again: what is compared then comes from the disk, not from memory
  say("Checking every file", 0.85)
  at = try opened(start, force: true)
  for name in try FileManager.default.subpathsOfDirectory(atPath: new.folder) {
    let from = new.folder + "/" + name
    var folder: ObjCBool = false
    guard FileManager.default.fileExists(atPath: from, isDirectory: &folder) else { throw Reason("Checking stopped.") }
    if folder.boolValue { continue }
    guard FileManager.default.contentsEqual(atPath: from, andPath: at + "/" + name) else { throw Reason(stringLiteral: "\(name) was not written right.") }
  }
  mkdir(at + "/fortuan", 0o755)
  let line = own.uuid + "\n", f = open(at + first, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0o644)
  guard f >= 0 else { throw Reason("The last file could not be written.") }
  let n = line.withCString { write(f, $0, strlen($0)) }
  guard fsync(f) == 0, close(f) == 0, n == line.utf8.count else { throw Reason("The last file could not be written.") }
  at = try opened(start, force: true)
  guard try String(contentsOfFile: at + first, encoding: .utf8) == line else { throw Reason("The last file was not written right.") }
}
