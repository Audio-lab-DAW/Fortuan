// fortuan-os-disk: the only program of this app that changes a disk. The app starts it as administrator.
//
//   fortuan-os-disk look                                       the places, as JSON (reads only)
//   fortuan-os-disk plan KIND TARGET BYTES                     the plan's number (reads only)
//   fortuan-os-disk beside TARGET BYTES FILES.zip SHA256 PLAN  makes room beside macOS with Apple's diskutil, puts the files in
//   fortuan-os-disk fill PART FILES.zip SHA256 PLAN            puts the files into room that was made before
//   fortuan-os-disk write TARGET IMAGE.img.xz SHA256 PLAN      erases a whole outside disk and writes the image
//
// PLAN is a checksum over what the person was shown (DiskPlan's seal). It is made again from the disks as they are at that
// moment; one difference and nothing is changed.
import CryptoKit
import DiskPlan
import Foundation

let statusFolder = "/Library/Application Support/Fortuan OS"
var statusFile: Int32 = -1

func ask(_ program: String, _ args: [String]) -> Data? {
  let p = Process(), out = Pipe()
  p.executableURL = URL(fileURLWithPath: program); p.arguments = args
  p.environment = ["PATH": "/usr/bin:/bin:/usr/sbin:/sbin", "LANG": "en_US.UTF-8", "LC_ALL": "en_US.UTF-8"]
  p.standardOutput = out; p.standardError = FileHandle.nullDevice; p.standardInput = FileHandle.nullDevice
  guard (try? p.run()) != nil else { return nil }
  let d = out.fileHandleForReading.readDataToEndOfFile()
  p.waitUntilExit()
  return p.terminationStatus == 0 ? d : nil
}

/// diskutil's own words, also when it fails.
func heard(_ args: [String]) -> String {
  let p = Process(), out = Pipe()
  p.executableURL = URL(fileURLWithPath: "/usr/sbin/diskutil"); p.arguments = args
  p.environment = ["PATH": "/usr/bin:/bin:/usr/sbin:/sbin", "LANG": "en_US.UTF-8", "LC_ALL": "en_US.UTF-8"]
  p.standardOutput = out; p.standardError = out; p.standardInput = FileHandle.nullDevice
  guard (try? p.run()) != nil else { return "" }
  let d = out.fileHandleForReading.readDataToEndOfFile(); p.waitUntilExit()
  let words = String(decoding: d, as: UTF8.self)
  print(words)
  return words
}

/// The app reads the last line of status.txt in statusFolder. A folder of root's own: no other program can lead it elsewhere.
var said = ""
func say(_ what: String, _ part: Double) {
  let line = "\(Int(part * 100)) \(what)\n"
  if line == said { return }
  said = line
  _ = line.withCString { write(2, $0, strlen($0)) }  // not FileHandle: that ends the program when nobody listens any more
  if statusFile >= 0 { _ = line.withCString { write(statusFile, $0, strlen($0)) } }
}
func stop(_ why: String) -> Never { say("NO: " + why, 0); print(why); exit(1) }

/// The disks as they are now. The trial build (-DTRIAL, never shipped) looks at one disk image instead and refuses every real disk.
func disks() throws -> (Inventory, only: String?) {
  var inv = try readInventory(ask, plugged: plugged, label: label)
  #if TRIAL
  guard let id = ProcessInfo.processInfo.environment["TRIAL_DISK"], let n = inv.disks.firstIndex(where: { $0.id == id }), inv.disks[n].isVirtual == true,
        let i = ask("/usr/sbin/diskutil", ["info", id]).flatMap({ String(data: $0, encoding: .utf8) }), i.contains("Disk Image") else { throw Reason(stringLiteral: "The trial build only takes a disk image.") }
  if ProcessInfo.processInfo.environment["TRIAL_AS"] == "inside" {
    // the disk image stands in for the MacBook's own disk
    let box = inv.containers.first { c in inv.disks[n].parts.contains { c.stores.contains($0.id) } }
    inv.disks[n].isInside = true; inv.disks[n].isVirtual = false
    inv.bootContainer = box?.id; inv.bootMinimum = box.flatMap { leastSize(of: $0.id, ask) }
    inv.model = theModel; inv.onCharger = true; inv.backupRunning = false; inv.encrypting = false
    return (inv, nil)
  }
  inv.disks[n].isInside = false
  return (inv, id)
  #else
  return (inv, nil)
  #endif
}
func number(_ seal: String) -> String { seal.isEmpty ? "" : String(SHA256.hash(data: Data(seal.utf8)).map { String(format: "%02x", $0) }.joined().prefix(24)) }

/// The place as it is now, only if it is still what the person saw.
func confirmed(_ kinds: [Kind], _ target: String, _ size: Int64, _ plan: String) throws -> (Inventory, Place) {
  let (inv, only) = try disks()
  guard let p = places(inv, only: only, downloaded: true).first(where: { kinds.contains($0.kind) && $0.target == target }) else { throw Reason(stringLiteral: "This place is not there any more. Nothing was changed.") }
  if let no = p.no { throw Reason(stringLiteral: no) }
  let now = number(seal(inv, p, size: size))
  guard !now.isEmpty, now == plan else { throw Reason(stringLiteral: "The disk has changed since you chose it. Nothing was changed.") }
  return (inv, p)
}

/// From here on the work goes to its end, also when the app is closed; and the Mac stays awake.
func holdOn() {
  _ = setsid()
  for s in [SIGHUP, SIGINT, SIGTERM, SIGPIPE] { signal(s, SIG_IGN) }
  let awake = Process()
  awake.executableURL = URL(fileURLWithPath: "/usr/bin/caffeinate"); awake.arguments = ["-ims", "-w", "\(getpid())"]
  try? awake.run()
}

func alone() throws {
  guard getuid() == 0 else { throw Reason(stringLiteral: "This needs an administrator.") }
  try? FileManager.default.createDirectory(atPath: statusFolder, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o755, .ownerAccountID: 0])
  var st = stat()
  guard lstat(statusFolder, &st) == 0, st.st_mode & S_IFMT == S_IFDIR, st.st_uid == 0, st.st_mode & 0o022 == 0 else { throw Reason(stringLiteral: "Install the Fortuan OS app again.") }
  let l = open(statusFolder + "/lock", O_RDWR | O_CREAT | O_NOFOLLOW, 0o600)
  guard l >= 0, flock(l, LOCK_EX | LOCK_NB) == 0 else { throw Reason(stringLiteral: "Fortuan OS is being put in place or removed already.") }
  statusFile = open(statusFolder + "/status.txt", O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0o644)
}

let a = Array(CommandLine.arguments.dropFirst())
do {
  switch a.first {
  case "look" where a.count == 1:
    let (inv, only) = try disks()
    let list = places(inv, only: only).map { p -> [String: Any] in
      ["kind": p.kind.rawValue, "target": p.target, "name": p.name, "note": p.note, "no": p.no ?? "", "most": p.most, "loses": p.loses]
    }
    let d = try JSONSerialization.data(withJSONObject: ["model": inv.model, "places": list], options: [.sortedKeys, .prettyPrinted])
    print(String(data: d, encoding: .utf8)!)

  case "plan" where a.count == 4:
    let (inv, only) = try disks()
    guard let k = Kind(rawValue: a[1]), let size = Int64(a[3]), let p = places(inv, only: only).first(where: { $0.kind == k && $0.target == a[2] }) else { throw Reason(stringLiteral: "This place is not there any more.") }
    if let no = p.no { throw Reason(stringLiteral: no) }
    print(number(seal(inv, p, size: size)))

  case "beside" where a.count == 6:
    guard let size = Int64(a[2]) else { throw Reason(stringLiteral: "The size does not fit.") }
    try alone()
    say("Checking the disk", 0.02)
    _ = try confirmed([.beside], a[1], size, a[5])
    let files = try unpacked(URL(fileURLWithPath: a[3]), sha: a[4]); defer { files.remove() }
    let (before, p) = try confirmed([.beside], a[1], size, a[5])
    let command = try besideCommand(before, p, size: size)
    holdOn()
    say("Making room beside macOS", 0.1)
    let du = Process(), out = Pipe()
    du.executableURL = URL(fileURLWithPath: "/usr/sbin/diskutil"); du.arguments = command
    du.environment = ["PATH": "/usr/bin:/bin:/usr/sbin:/sbin", "LANG": "en_US.UTF-8", "LC_ALL": "en_US.UTF-8"]
    du.standardOutput = out; du.standardError = out; du.standardInput = FileHandle.nullDevice
    try du.run()
    let words = String(data: out.fileHandleForReading.readDataToEndOfFile(), encoding: .utf8) ?? ""
    du.waitUntilExit()
    print(words)
    say("Looking again", 0.9)
    // macOS may need a moment to show the new parts and their names
    var after: Inventory?, bad: [String] = []
    for turn in 0..<10 {
      if turn > 0 { sleep(3) }
      after = (try? disks())?.0
      bad = after.map { besideProblems(before: before, after: $0, p, size: size) } ?? []
      if after != nil && (bad.isEmpty || (du.terminationStatus != 0 && turn >= 2)) { break }
    }
    guard let after = after else { throw Reason(stringLiteral: "macOS was asked to make room, but does not show its disks now. Restart the Mac and look in Disk Utility.") }
    // an error at the very end, with every part there and nothing else changed, is no reason to stop
    if du.terminationStatus != 0 && !bad.isEmpty {
      let box = { (i: Inventory) in i.containers.first { $0.id == i.bootContainer }?.size }
      let same = after.disk(p.target)?.parts == before.disk(p.target)?.parts && box(after) == box(before)
      let why = words.split(separator: "\n").last(where: { $0.contains("rror") }).map(String.init) ?? "Error \(du.terminationStatus)"
      throw Reason(stringLiteral: "macOS could not make room. \(same ? "The disk is as it was. \(why)" : "It stopped halfway. \(why) " + giveBack(before: before, after: after, p))")
    }
    if !bad.isEmpty { throw Reason(stringLiteral: "Not as planned: " + bad.joined(separator: " ") + " " + giveBack(before: before, after: after, p)) }
    guard let made = after.disk(p.target).flatMap(madeParts) else { throw Reason(stringLiteral: "The new parts are not as planned.") }
    do { try fill(made.start, own: made.own, with: files) } catch { throw Reason(stringLiteral: "The room is there, but putting the files in did not finish: \((error as? Reason)?.text ?? error.localizedDescription) Choose Room for Fortuan to go on.") }
    say("DONE", 1)

  case "fill" where a.count == 5:
    try alone()
    say("Checking the disk", 0.02)
    _ = try confirmed([.part], a[1], 0, a[4])
    let files = try unpacked(URL(fileURLWithPath: a[2]), sha: a[3]); defer { files.remove() }
    let (inv, p) = try confirmed([.part], a[1], 0, a[4])
    guard let made = inv.disks.first(where: { $0.parts.contains { $0.id == p.target } }).flatMap(madeParts), made.own.id == p.target else { throw Reason(stringLiteral: "The room is not as it was made. Nothing was changed.") }
    holdOn()
    try fill(made.start, own: made.own, with: files)
    say("DONE", 1)

  case "remove" where a.count == 3:
    try alone()
    say("Checking the disk", 0.02)
    let (before, p) = try confirmed([.remove], a[1], 0, a[2])
    guard let d = before.disk(p.target), let box = before.containers.first(where: { $0.id == before.bootContainer }), box.stores.count == 1 else { throw Reason(stringLiteral: "The disk was not found. Nothing was changed.") }
    let ours = fortuanParts(d)
    holdOn()
    var gone = 0, began = false
    /// Read again before every step, and the part is found by its own number: ids like disk0s4 can move.
    func now(_ grown: Bool) throws -> Inventory {
      var bad = ["macOS does not show its disks now."], inv: Inventory?
      for turn in 0..<5 where !bad.isEmpty {
        if turn > 0 { sleep(3) }
        inv = (try? disks())?.0
        if let i = inv { bad = removeProblems(before: before, after: i, p, grown: grown) }
      }
      guard let i = inv, bad.isEmpty else { throw Reason(stringLiteral: bad.joined(separator: " ")) }
      return i
    }
    /// Not by force: a file that is open in a part stops this, and says so.
    func letGo(_ one: Part) throws {
      guard shut(one, force: false) else { throw Reason(stringLiteral: "Something in the part \(called(one)) is open. Close it and try again.") }
    }
    func called(_ one: Part) -> String { one.name.isEmpty ? one.label : one.name }
    let shown = ours.filter { isMounted($0.id) }
    var words = ""
    do {
      _ = try now(false)
      for one in ours { try letGo(one) }  // all of them before the first one goes
      for one in ours where one.name.uppercased() == partName { try mustBeEmpty(one) }
      for one in ours {
        say(one.content.hasPrefix("Linux") || one.name.uppercased() == partName ? "Removing Fortuan OS" : "Removing \(called(one))", 0.1 + 0.1 * Double(gone))
        var it: Part?
        for turn in 0..<5 where it == nil {  // macOS can need a moment to show a name
          if turn > 0 { sleep(2) }
          it = try now(false).disk(p.target)?.parts.first { $0 == one }
        }
        guard let it = it else { throw Reason(stringLiteral: "\(called(one)) is not the same any more.") }
        try letGo(it)
        began = true
        words = heard(["eraseVolume", "free", "free", it.id])  // what counts is whether it is gone
        guard try now(false).disk(p.target)?.parts.contains(where: { $0.uuid == one.uuid }) == false else { throw Reason(stringLiteral: "macOS did not remove \(called(one)).") }
        gone += 1
      }
      say("Giving the room back to macOS", 0.5)
      _ = try now(false)
      began = true
      // diskutil can say it is done when only the part has grown and the container in it has not (seen on macOS 15). It refuses
      // the same size again, so the part goes to half of what is missing and then to all of it. It never gets smaller than the
      // container.
      words = heard(["apfs", "resizeContainer", box.stores[0], "0"])
      for turn in 0..<5 {
        do { _ = try now(true); break } catch { if turn == 4 { throw error } }
        if let i = (try? disks())?.0, let part = i.disk(p.target)?.parts.first(where: { $0.id == box.stores[0] }), let size = i.containers.first(where: { $0.id == box.id })?.size, part.size - size > gigabyte {
          _ = heard(["apfs", "resizeContainer", box.stores[0], "\(size + (part.size - size) / 2)B"])
        }
        words = heard(["apfs", "resizeContainer", box.stores[0], "0"])
      }
    } catch {
      if !began { for one in shown { _ = did("/usr/sbin/diskutil", ["mount", one.id]) } }  // back in the Finder
      let why = (error as? Reason)?.text ?? error.localizedDescription
      let mac = words.split(separator: "\n").last(where: { $0.contains("rror") }).map { " " + $0 } ?? ""
      throw Reason(stringLiteral: why + mac + (began ? " Press Choose Again to go on from here." : " Nothing was removed."))
    }
    say("DONE", 1)

  case "write" where a.count == 5:
    try alone()
    let (inv, p) = try confirmed([.stick, .disk], a[1], 0, a[4])
    let sha = a[3].lowercased()
    guard sha.count == 64, sha.allSatisfy({ $0.isHexDigit }), let size = inv.disk(p.target)?.size, let one = inv.disk(p.target)?.plugged else { throw Reason(stringLiteral: "The checksum is missing.") }
    holdOn()
    do {
      try writeImage(URL(fileURLWithPath: a[2]), sha: sha, to: p.target, size: size, 
                     check: { _ = try confirmed([.stick, .disk], a[1], 0, a[4]) },
                     unmount: { ask("/usr/sbin/diskutil", ["unmountDisk", p.target]) != nil }, same: { plugged(p.target) == one },
                     free: {
                       let free = ["eraseDisk", "free", "EMPTY", "GPT", p.target]
                       if did("/usr/sbin/diskutil", free) { return true }
                       // It was let go of once without force, so no file was open; macOS itself has it again (seen on macOS 15).
                       _ = did("/usr/sbin/diskutil", ["unmountDisk", "force", p.target])
                       return heard(free).contains("Finished erase")
                     }, say: say)
    } catch {
      _ = ask("/usr/sbin/diskutil", ["mountDisk", p.target])  // as it was, if nothing was written yet
      throw error
    }
    _ = ask("/usr/sbin/diskutil", ["eject", p.target])
    say("DONE", 1)

  default:
    FileHandle.standardError.write(Data("fortuan-os-disk look | plan KIND TARGET BYTES | beside TARGET BYTES FILES SHA256 PLAN | fill PART FILES SHA256 PLAN | write TARGET IMAGE SHA256 PLAN | remove TARGET PLAN\n".utf8))
    exit(64)
  }
} catch let r as Reason { stop(r.text)
} catch let u as Unreadable { stop("macOS did not tell \(u.what). Nothing was changed.")
} catch { stop(error.localizedDescription) }
