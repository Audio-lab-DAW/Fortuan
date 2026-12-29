import XCTest
@testable import DiskPlan

/// A 2017 MacBook Pro as it comes: a 512 GB disk with its start part and one APFS container, macOS running from it.
func macbook() -> Inventory {
  var i = Inventory()
  i.model = theModel; i.onCharger = true; i.backupRunning = false; i.encrypting = false
  i.bootContainer = "disk1"; i.bootMinimum = 280 * gigabyte
  i.disks = [
    Disk(id: "disk0", name: "APPLE SSD SM0512L", size: 500_277_792_768, scheme: "GUID_partition_scheme", isInside: true, isVirtual: false, isWritable: true, isUSB: false, isFailing: false, plugged: 1, parts: [
      Part(id: "disk0s1", content: "EFI", name: "EFI", size: 314_572_800, uuid: "E"), Part(id: "disk0s2", content: "Apple_APFS", name: "", size: 499_963_174_912, uuid: "A")]),
    Disk(id: "disk1", name: "AppleAPFSMedia", size: 499_963_174_912, scheme: "", isInside: true, isVirtual: true, isWritable: true, isUSB: false, isFailing: false, plugged: 2, parts: []),
  ]
  i.containers = [Container(id: "disk1", stores: ["disk0s2"], size: 499_963_174_912, free: 237 * gigabyte, volumes: [
    Volume(id: "disk1s1", name: "Macintosh HD", roles: ["System"], used: 15 * gigabyte), Volume(id: "disk1s2", name: "Data", roles: ["Data"], used: 240 * gigabyte)])]
  return i
}
func usb(_ id: String = "disk4", _ size: Int64 = 32 * gigabyte, name: String = "SanDisk Ultra", parts: [Part]? = nil) -> Disk {
  Disk(id: id, name: name, size: size, scheme: "GUID_partition_scheme", isInside: false, isVirtual: false, isWritable: true, isUSB: true, isFailing: false, plugged: 3,
       parts: parts ?? [Part(id: id + "s1", content: "Microsoft Basic Data", name: "PHOTOS", size: size - gigabyte, uuid: "P" + id)])
}
func beside(_ i: Inventory) -> Place { places(i)[0] }

final class PlacesTests: XCTestCase {
  func testBesideMacOS() throws {
    let i = macbook(), p = beside(i)
    XCTAssertNil(p.no)
    XCTAssertEqual(p.target, "disk0")
    XCTAssertEqual(p.limit, 212 * gigabyte); XCTAssertEqual(p.most, 208 * gigabyte)  // 237 free, 25 stay, 4 for the download
    XCTAssertEqual(try besideCommand(i, p, size: 64 * gigabyte), ["apfs", "resizeContainer", "disk0s2", "435963174912b", "FAT32", "FORTUANMAC", "1999998976b", "FAT32", "FORTUAN", "53999996928b", "ExFAT", "FORTUANSWAP", "0b"])
    XCTAssertEqual(try besideCommand(i, p, size: 31 * gigabyte).suffix(6), ["FAT32", "FORTUANMAC", "1999998976b", "FAT32", "FORTUAN", "0b"])
    for bad in [0, -1, 11 * gigabyte, 14 * gigabyte, 213 * gigabyte, Int64.max] as [Int64] { XCTAssertThrowsError(try besideCommand(i, p, size: bad), "\(bad)") }
    for g in 15...200 { XCTAssertGreaterThanOrEqual(newParts(Int64(g) * gigabyte)[1].size, leastPart); XCTAssertEqual(newParts(Int64(g) * gigabyte).reduce(0) { $0 + $1.size }, Int64(g) * gigabyte) }
  }

  func testDiskutilsOwnLimitCounts() {
    var i = macbook(); i.bootMinimum = 480 * gigabyte
    XCTAssertEqual(beside(i).most, 15 * gigabyte)
    i.bootMinimum = 490 * gigabyte; XCTAssertNotNil(beside(i).no)
    i.bootMinimum = 487 * gigabyte; XCTAssertNotNil(beside(i).no)  // 12 to 13 GB to give: enough once the download is on the disk
    XCTAssertNotNil(places(i, downloaded: true)[0].no)
    i.bootMinimum = 484 * gigabyte; XCTAssertNotNil(beside(i).no); XCTAssertNil(places(i, downloaded: true)[0].no)
    i.bootMinimum = nil; XCTAssertNotNil(beside(i).no)
    i = macbook(); i.containers[0].free = 36 * gigabyte; XCTAssertNotNil(beside(i).no)
  }

  /// Everything unusual about the inside disk is a no, and nothing can be run then.
  func testInsideDiskIsRefused() {
    let cases: [(String, (inout Inventory) -> Void)] = [
      ("another Mac", { $0.model = "MacBookPro15,1" }), ("no model", { $0.model = "" }), ("battery", { $0.onCharger = false }),
      ("backup runs", { $0.backupRunning = true }), ("backup not known", { $0.backupRunning = nil }),
      ("FileVault works", { $0.encrypting = true }), ("FileVault not known", { $0.encrypting = nil }),
      ("no boot container", { $0.bootContainer = nil }), ("boot container is not listed", { $0.bootContainer = "disk9" }),
      ("Fusion", { $0.containers[0].stores = ["disk0s2", "disk2s2"] }), ("no store", { $0.containers[0].stores = [] }),
      ("runs from outside", { $0.disks[0].isInside = false }), ("inside not known", { $0.disks[0].isInside = nil }),
      ("a disk image", { $0.disks[0].isVirtual = true }), ("virtual not known", { $0.disks[0].isVirtual = nil }),
      ("read only", { $0.disks[0].isWritable = false }), ("old list of parts", { $0.disks[0].scheme = "FDisk_partition_scheme" }), ("failing", { $0.disks[0].isFailing = true }),
      ("no start part", { $0.disks[0].parts.removeFirst() }), ("start part elsewhere", { $0.disks[0].parts.reverse() }),
      ("Boot Camp", { $0.disks[0].parts.append(Part(id: "disk0s3", content: "Microsoft Basic Data", name: "BOOTCAMP", size: 60 * gigabyte, uuid: "W")) }),
      ("Windows' own part", { $0.disks[0].parts.append(Part(id: "disk0s3", content: "Windows Recovery", name: "", size: gigabyte, uuid: "W")) }),
      ("a second container behind", { $0.disks[0].parts.append(Part(id: "disk0s3", content: "Apple_APFS", name: "", size: 60 * gigabyte, uuid: "B")) }),
      ("Fortuan OS has moved in", { $0.disks[0].parts += [Part(id: "disk0s3", content: "EFI", name: "", size: 2 * gigabyte, uuid: "S"), Part(id: "disk0s4", content: "Linux Filesystem", name: "", size: 60 * gigabyte, uuid: "L")] }),
      ("Linux", { $0.disks[0].parts.append(Part(id: "disk0s3", content: "Linux Filesystem", name: "", size: 60 * gigabyte, uuid: "L")) }),
      ("Fortuan is there", { $0.disks[0].parts.append(Part(id: "disk0s3", content: "Microsoft Basic Data", name: "FORTUAN", size: 60 * gigabyte, uuid: "F")) }),
      ("unused room", { $0.disks[0].size += 5 * gigabyte }),
      ("two disks claim the part", { $0.disks.append($0.disks[0]) }),
    ]
    for (what, change) in cases {
      var i = macbook(); change(&i)
      let p = beside(i)
      XCTAssertNotNil(p.no, what)
      XCTAssertThrowsError(try besideCommand(i, p, size: 64 * gigabyte), what)
      var forced = p; forced.no = nil; forced.limit = 400 * gigabyte   // even a place without its no does not get past insideDisk
      if case .failure = insideDisk(i) { XCTAssertThrowsError(try besideCommand(i, forced, size: 64 * gigabyte), what) }
    }
  }

  func testThePartOfBefore() {
    var i = macbook()
    i.disks[0].parts.append(Part(id: "disk0s3", content: "Microsoft Basic Data", name: "FORTUAN", size: 60 * gigabyte, uuid: "F"))
    XCTAssertEqual(places(i).map { $0.kind }, [.beside, .part, .remove]); XCTAssertNil(places(i)[1].no); XCTAssertNotNil(places(i)[0].no)
    for small in [11, 14] as [Int64] { i.disks[0].parts[2].size = small * gigabyte; XCTAssertTrue(places(i)[1].no!.hasPrefix("Too small")) }
    i.disks[0].parts[2].size = 60 * gigabyte; i.disks[0].parts[2].content = "Apple_CoreStorage"; XCTAssertEqual(places(i)[1].no, "This part has another format. Erase it in Disk Utility as MS-DOS (FAT).")
    i.disks[0].parts[2].content = "Microsoft Basic Data"
    // with the small part: Fortuan OS can go in, as often as needed
    i.disks[0].parts.insert(Part(id: "disk0s4", content: "Microsoft Basic Data", name: "FORTUANMAC", size: 2 * gigabyte, uuid: "S"), at: 2)
    XCTAssertEqual(places(i).filter { $0.no == nil }.map { $0.target }, ["disk0s3", "disk0"])  // and it can be removed
    for change in [{ $0.model = "MacBookPro15,1" }, { $0.onCharger = false }, { $0.backupRunning = nil }, { $0.disks[0].parts[2].content = "EFI" }, { $0.disks[0].parts[2].size = 60 * gigabyte }, { $0.disks[0].parts[2].uuid = "" },
                   { $0.disks[0].parts[3].content = "Linux Filesystem" }, { $0.disks[0].parts[3].size = 11 * gigabyte }, { $0.disks[0].parts.append($0.disks[0].parts[3]) }, { $0.disks[0].isInside = false }] as [(inout Inventory) -> Void] {
      var j = i; change(&j); XCTAssertFalse(places(j).contains { $0.kind == .part && $0.no == nil })
    }
  }

  /// Ilja's MacBook, 27 December 2026: a FAT part FORTUAN made in Disk Utility beside macOS, and nothing of Fortuan OS yet.
  func given() -> Inventory {
    var i = macbook()
    i.disks[0].size = 251_000_193_024; i.disks[0].parts[1].size = 150_600_000_512
    i.disks[0].parts.append(Part(id: "disk0s3", content: "Microsoft Basic Data", name: "FORTUAN", size: 100_084_875_264, uuid: "F"))
    i.containers[0].size = 150_600_000_512; i.containers[0].free = 19 * gigabyte; i.bootMinimum = 140 * gigabyte
    return i
  }
  func testAPartMadeByHand() throws {
    let i = given(), p = places(i)[1]
    XCTAssertEqual(places(i)[0].no, "Fortuan has its room already."); XCTAssertNil(p.no); XCTAssertEqual(p.target, "disk0s3")
    XCTAssertEqual(try splitCommand(i, p), ["splitPartition", "disk0s3", "3", "FAT32", "FORTUANMAC", "1999998976b", "FAT32", "FORTUAN", "90084872192b", "ExFAT", "FORTUANSWAP", "R"])
    XCTAssertThrowsError(try splitCommand(i, places(i)[0]))
    let cases: [(String, (inout Inventory) -> Void)] = [
      ("another Mac", { $0.model = "MacBookPro15,1" }), ("battery", { $0.onCharger = false }), ("backup", { $0.backupRunning = nil }), ("FileVault", { $0.encrypting = true }),
      ("outside", { $0.disks[0].isInside = false }), ("failing", { $0.disks[0].isFailing = true }), ("no uuid", { $0.disks[0].parts[2].uuid = "" }), ("another name", { $0.disks[0].parts[2].name = "PHOTOS" }),
      ("another format", { $0.disks[0].parts[2].content = "Apple_CoreStorage" }), ("too small", { $0.disks[0].parts[2].size = 14 * gigabyte }),
      ("two of them", { $0.disks[0].parts.append(Part(id: "disk0s4", content: "Microsoft Basic Data", name: "FORTUAN", size: 60 * gigabyte, uuid: "G")) }),
      ("the shared part is there", { $0.disks[0].parts.append(Part(id: "disk0s4", content: "Microsoft Basic Data", name: "FORTUANSWAP", size: 8 * gigabyte, uuid: "G")) }),
      ("Boot Camp", { $0.disks[0].parts.append(Part(id: "disk0s4", content: "Microsoft Basic Data", name: "BOOTCAMP", size: 60 * gigabyte, uuid: "W")) }),
      ("Linux", { $0.disks[0].parts.append(Part(id: "disk0s4", content: "Linux Filesystem", name: "", size: 60 * gigabyte, uuid: "L")) }),
      ("a part behind it", { $0.disks[0].parts.append(Part(id: "disk0s4", content: "Apple_HFS", name: "Work", size: 60 * gigabyte, uuid: "K")) }),
    ]
    for (what, change) in cases {
      var j = i; change(&j)
      XCTAssertFalse(places(j).contains { $0.kind == .part && $0.no == nil }, what)
      for q in places(j) where q.kind == .part { XCTAssertThrowsError(try splitCommand(j, q), what) }
      if j.disks != i.disks && what != "failing" { XCTAssertNotEqual(seal(i, p, size: 0), seal(j, p, size: 0), what) }
    }
    // it is erased first, whatever format it has; afterwards only that part may differ
    XCTAssertEqual(p.loses, ["everything in the part FORTUAN"]); XCTAssertEqual(try emptyCommand(i, p), ["eraseVolume", "FAT32", "FORTUAN", "disk0s3"])
    var journaled = i; journaled.disks[0].parts[2].content = "Apple_HFS"; let q = places(journaled)[1]
    XCTAssertEqual(try emptyCommand(journaled, q), ["eraseVolume", "FAT32", "FORTUAN", "disk0s3"]); XCTAssertThrowsError(try splitCommand(journaled, q))
    XCTAssertEqual(emptied(before: journaled, after: i, q), p); XCTAssertNil(emptied(before: journaled, after: journaled, q))
    var moved = i; moved.disks[0].parts[2].id = "disk0s4"; moved.disks[0].parts[2].size += 134217728  // macOS gives it another number
    XCTAssertEqual(emptied(before: journaled, after: moved, q)?.target, "disk0s4")
    for change in [{ $0.disks[0].parts[1].size -= 4096 }, { $0.disks[0].parts[2].size -= 2 * gigabyte }, { $0.disks[0].parts[2].id = "disk0s2" }, { $0.disks[0].parts[2].name = "" }, { $0.disks[0].parts[0].uuid = "X" }, { $0.disks[0].plugged = 99 }, { $0.containers[0].size -= 4096 }] as [(inout Inventory) -> Void] {
      var j = i; change(&j); XCTAssertNil(emptied(before: journaled, after: j, q))
    }
    // it failed on the way, so the part has no name or format: the same call again, but never once anything else has changed
    XCTAssertNotNil(onlyItChanged(before: journaled, after: i, q))
    var bare = journaled; bare.disks[0].parts[2].name = ""; bare.disks[0].parts[2].content = ""; XCTAssertEqual(onlyItChanged(before: journaled, after: bare, q)?.id, "disk0s3")
    for change in [{ $0.disks[0].parts[1].size -= 4096 }, { $0.disks[0].parts[2].size -= 2 * gigabyte }, { $0.disks[0].parts[0].uuid = "X" }, { $0.disks[0].plugged = 99 }, { $0.containers[0].size -= 4096 }, { $0.disks[0].parts.removeLast() }] as [(inout Inventory) -> Void] {
      var j = bare; change(&j); XCTAssertNil(onlyItChanged(before: journaled, after: j, q))
    }
    var kept = p; kept.loses = []; XCTAssertThrowsError(try emptyCommand(i, kept))  // never without the person's yes
    for t in ["disk0", "disk0s1", "disk0s2", "disk1", ""] { XCTAssertThrowsError(try emptyCommand(i, Place(kind: .part, target: t, name: "", note: "", no: nil, loses: ["x"])), t) }
    // macOS's part, the start part, a whole disk: never, also when the place says yes
    for t in ["disk0", "disk0s1", "disk0s2", "disk1", ""] { XCTAssertThrowsError(try splitCommand(i, Place(kind: .part, target: t, name: "", note: "", no: nil)), t) }
  }
  /// The power failed while the part was divided: what the app offers then.
  func testHalfway() {
    let i = given(), own = i.disks[0].parts[2], text = recordText(i.disks[0], own: own)
    func now(_ left: [Part], record: String? = nil) -> Inventory { var j = i; j.record = record ?? text; j.disks[0].parts = Array(i.disks[0].parts.prefix(2)) + left; return j }
    func part(_ n: Int, _ name: String, _ size: Int64) -> Part { Part(id: "disk0s\(n)", content: "Microsoft Basic Data", name: name, size: size, uuid: "N\(n)") }
    let new = newParts(own.size).enumerated().map { part($0.offset + 3, "", $0.element.size - 134_217_728) }
    XCTAssertNil(halfway(i)); XCTAssertNil(halfway(now([own])))  // nothing had happened yet
    XCTAssertNil(places(now([own]))[1].no)
    // the list is written, the formats are missing: the app goes on, also when the first ones are done
    for done in 0...2 {
      var left = new; for n in 0..<done { left[n].name = newParts(own.size)[n].name }
      let j = now(left), h = halfway(j)
      XCTAssertEqual(h?.whole, true); XCTAssertEqual(places(j).filter { $0.no == nil }.map { $0.name }, ["Room for Fortuan"]); XCTAssertEqual(places(j)[1].target, "disk0s3")
      XCTAssertEqual(finishCommands(h!).map { $0.command }, Array([["eraseVolume", "FAT32", "FORTUANMAC", "disk0s3"], ["eraseVolume", "FAT32", "FORTUAN", "disk0s4"], ["eraseVolume", "ExFAT", "FORTUANSWAP", "disk0s5"]].dropFirst(done)))
      XCTAssertTrue(finishCommands(h!).allSatisfy { $0.part.name.isEmpty })  // one that has its name is never erased
      XCTAssertThrowsError(try splitCommand(j, places(j)[1]))
    }
    // the old name where the old part began
    var first = new; first[0].name = "FORTUAN"
    XCTAssertEqual(halfway(now(first))?.whole, true); XCTAssertEqual(finishCommands(halfway(now(first))!).map { $0.command[2] }, ["FORTUANMAC", "FORTUAN", "FORTUANSWAP"])
    first[2].name = "FORTUAN"; XCTAssertEqual(halfway(now(first))?.whole, false)
    // the old part, never divided, without its name: it may be full, so nothing is offered
    var bare = own; bare.name = ""
    XCTAssertEqual(halfway(now([bare]))?.whole, false); XCTAssertTrue(finishCommands(halfway(now([bare]))!).isEmpty)
    XCTAssertTrue(places(now([bare]))[0].no!.hasPrefix("macOS cannot open the part FORTUAN now.")); XCTAssertFalse(places(now([bare])).contains { $0.no == nil })
    // something else is left: the way back is said, and nothing is offered
    var kept = new; kept[0].name = "FORTUAN"; kept[1].name = "FORTUAN"; kept[2].name = "FORTUANSWAP"  // every part has a name, but the first one still has the old part's
    XCTAssertEqual(halfway(now(kept))?.whole, true); XCTAssertEqual(finishCommands(halfway(now(kept))!).map { $0.part.id }, [kept[0].id])
    let odd = now([new[0]]); XCTAssertEqual(halfway(odd)?.whole, false); XCTAssertTrue(finishCommands(halfway(odd)!).isEmpty)
    XCTAssertTrue(places(odd)[0].no!.contains("sudo diskutil eraseVolume free free disk0s3 && sudo diskutil apfs resizeContainer disk0s2 0")); XCTAssertFalse(places(odd).contains { $0.no == nil })
    // without the note, with another disk's note or a cut-off one, or when anything else has changed: nothing is taken for ours
    var named = new; for n in 0..<3 { named[n].name = "PHOTOS" }
    var moved = now(new); moved.disks[0].parts[1].size -= 4096
    var bigger = now(new); bigger.disks[0].size += 512
    for j in [now(new, record: ""), now(new, record: String(text.dropLast(4))), now(new, record: text.replacingOccurrences(of: " A ", with: " B ")), now(new, record: text.replacingOccurrences(of: "part disk0s2", with: "part disk0s9")), now(named), moved, bigger] {
      XCTAssertNil(halfway(j)); XCTAssertFalse(places(j).contains { $0.no == nil })
    }
    var linux = new; linux[1].content = "Linux Filesystem"; XCTAssertNil(halfway(now(linux)))
    XCTAssertNil(halfway(now(new + [part(6, "", gigabyte * 20)])))  // more than the old part had room for
  }
  func testHowAPartBegins() {
    let size = 2 * gigabyte, zero = [UInt8](repeating: 0, count: 4096)
    func put(_ at: Int, _ v: [UInt8], _ b: [UInt8]) -> [UInt8] { var c = b; for (n, x) in v.enumerated() { c[at + n] = x }; return c }
    XCTAssertEqual(begins(zero, size: size), .nothing); XCTAssertEqual(begins([], size: size), .format)
    func fat(_ sectors: UInt32) -> [UInt8] { put(82, Array("FAT32".utf8), put(32, (0..<4).map { UInt8(sectors >> (8 * $0) & 255) }, put(11, [0, 16], put(510, [0x55, 0xaa], zero)))) }
    XCTAssertEqual(begins(fat(24_000_000), size: size), .rest); XCTAssertEqual(begins(fat(480_000), size: size), .format)  // 4096-byte sectors
    func ex(_ n: UInt32) -> [UInt8] { put(108, [12], put(72, (0..<4).map { UInt8(n >> (8 * $0) & 255) }, put(3, Array("EXFAT   ".utf8), zero))) }
    XCTAssertEqual(begins(ex(24_000_000), size: size), .rest); XCTAssertEqual(begins(ex(480_000), size: size), .format)
    for (at, v) in [(510, [0x55, 0xaa]), (3, Array("NTFS".utf8)), (32, Array("NXSB".utf8)), (1024, Array("H+".utf8)), (1080, [0x53, 0xef])] as [(Int, [UInt8])] { XCTAssertEqual(begins(put(at, v, zero), size: size), .format) }
  }
  func testTheFirstBlock() {
    var b = [UInt8](repeating: 0, count: 4096); XCTAssertFalse(isPlain(b))
    b[450] = 0xee; XCTAssertTrue(isPlain(b)); b[466] = 0x0b; XCTAssertFalse(isPlain(b)); b[450] = 0; XCTAssertFalse(isPlain(b)); XCTAssertFalse(isPlain([]))
  }
  func testLookingAfterDividing() {
    let i = given(), p = places(i)[1]
    var good = i; good.disks[0].parts.removeLast()
    for (n, q) in newParts(100_084_875_264).enumerated() { good.disks[0].parts.append(Part(id: "disk0s\(n + 3)", content: "Microsoft Basic Data", name: q.name, size: q.size - (n == 2 ? 268_435_456 : 0), uuid: "N\(n)")) }
    XCTAssertEqual(splitProblems(before: i, after: good, p), []); XCTAssertNotNil(madeParts(good.disks[0]))
    var kept = good; kept.disks[0].parts[2].uuid = i.disks[0].parts[2].uuid  // macOS keeps the old part's number for the first new one
    XCTAssertEqual(splitProblems(before: i, after: kept, p), [])
    kept.disks[0].parts[3].uuid = kept.disks[0].parts[2].uuid; XCTAssertNotEqual(splitProblems(before: i, after: kept, p), [])
    XCTAssertEqual(places(good).filter { $0.no == nil }.map { $0.name }, ["Room for Fortuan", "Remove Fortuan OS"])  // a second start goes on
    let wrong: [(inout Inventory) -> Void] = [
      { $0 = i }, { $0.disks[0].parts[0].size += 512 }, { $0.disks[0].parts.remove(at: 0) }, { $0.disks[0].parts[1].size -= 4096 }, { $0.disks[0].parts[1].uuid = "B" }, { $0.disks[0].parts[1].id = "disk0s9" },
      { $0.disks[0].parts.removeLast() }, { $0.disks[0].parts[2].content = "EFI" }, { $0.disks[0].parts[3].uuid = "" }, { $0.disks[0].parts[3].size -= 5 * gigabyte }, { $0.disks[0].parts[3].uuid = "F" },
      { $0.disks[0].parts.append(Part(id: "disk0s6", content: "Apple_APFS", name: "", size: 1, uuid: "Z")) }, { $0.disks[0].plugged = 9 }, { $0.disks[0].size += 512 }, { $0.disks.removeFirst() },
      { $0.containers[0].volumes.removeLast() }, { $0.containers[0].size -= 4096 }, { $0.containers[0].stores = ["disk0s3"] }, { $0.bootContainer = "disk3" }, { $0.containers = [] },
    ]
    for (n, w) in wrong.enumerated() { var j = good; w(&j); XCTAssertNotEqual(splitProblems(before: i, after: j, p), [], "\(n)") }
  }

  func testOutsideDisks() {
    var i = macbook()
    i.disks += [usb(), usb("disk5", 1000 * gigabyte, name: "Samsung T7")]
    let p = places(i)
    XCTAssertEqual(p.map { $0.target }, ["disk0", "disk4", "disk5"])
    XCTAssertEqual(p.map { $0.kind }, [.beside, .stick, .disk])
    XCTAssertEqual(p[1].loses, ["PHOTOS"]); XCTAssertEqual(p[2].note, "Outside disk, 1 TB, gets erased")
    XCTAssertTrue(p.allSatisfy { $0.no == nil })
  }

  /// An inside disk is never in the list of whole disks, and a second one neither.
  func testInsideDisksAreNeverErased() {
    var i = macbook()
    var second = usb("disk2"); second.isInside = true
    var unknown = usb("disk3"); unknown.isInside = nil
    i.disks += [second, unknown]
    XCTAssertEqual(places(i).map { $0.target }, ["disk0"])
    XCTAssertTrue(places(i).allSatisfy { $0.kind == .beside })
  }

  func testOutsideDisksThatAreRefused() {
    func check(_ what: String, _ change: (inout Inventory) -> Void) {
      var i = macbook(); i.disks.append(usb()); change(&i)
      let p = places(i).first { $0.target == "disk4" }
      XCTAssertNotNil(p, what); XCTAssertNotNil(p?.no, what)
    }
    func box(_ v: [Volume], stores: [String] = ["disk4s1"]) -> Container { Container(id: "disk6", stores: stores, size: 30 * gigabyte, free: 0, volumes: v) }
    check("runs from it") { $0.containers.append(box([])); $0.bootContainer = "disk6" }
    check("Time Machine, by its role") { $0.containers.append(box([Volume(id: "disk6s1", name: "x", roles: ["Backup"], used: 0)])) }
    check("Time Machine, by its name") { $0.backupVolumes = ["PHOTOS"] }
    check("Time Machine, by its place") { $0.backupVolumes = ["/Volumes/PHOTOS"] }
    check("APFS that macOS does not list") { $0.disks[2].parts[0].content = "Apple_APFS" }
    check("another macOS") { $0.containers.append(box([Volume(id: "disk6s1", name: "Mac", roles: ["System"], used: 0)])) }
    do {  // stopped halfway: the way back is said
      var i = macbook(); i.disks[0].parts.append(Part(id: "disk0s3", content: "Microsoft Basic Data", name: "FORTUANMAC", size: 2 * gigabyte, uuid: "S"))
      XCTAssertEqual(beside(i).no, "The room for Fortuan is not whole. What is in FORTUANMAC gets erased then: copy what you want to keep first. To give it back, in Terminal: sudo diskutil eraseVolume free free disk0s3 && sudo diskutil apfs resizeContainer disk0s2 0")
      // one that did not get its name yet goes back too, and never one that was there before
      let was = macbook(), at = beside(was); i.disks[0].parts.append(Part(id: "disk0s4", content: "Microsoft Basic Data", name: "", size: 9 * gigabyte, uuid: "N"))
      XCTAssertEqual(beside(i).no, "There is a part without a name on this disk. Look at it in Disk Utility.")
      XCTAssertTrue(giveBack(before: was, after: i, at).hasSuffix("in Terminal: sudo diskutil eraseVolume free free disk0s3 && sudo diskutil eraseVolume free free disk0s4 && sudo diskutil apfs resizeContainer disk0s2 0"))
      // a volume that came later is not what the person agreed to lose
      i = macbook(); i.disks.append(usb(parts: [Part(id: "disk4s1", content: "Apple_APFS", name: "", size: 31 * gigabyte, uuid: "P")])); i.containers.append(box([Volume(id: "disk6s1", name: "A", roles: [], used: 0)]))
      let one = places(i)[1], s = seal(i, one, size: 0); XCTAssertNil(one.no); XCTAssertEqual(one.loses, ["A"])
      i.containers[1].volumes.append(Volume(id: "disk6s2", name: "Family", roles: [], used: 0)); XCTAssertNotEqual(s, seal(i, places(i)[1], size: 0))
    }
    check("half of a Fusion Drive") { $0.containers.append(box([], stores: ["disk4s1", "disk7s1"])) }
    check("RAID") { $0.disks[2].parts[0].content = "Apple_RAID" }
    check("Thunderbolt") { $0.disks[2].isUSB = false }
    check("locked") { $0.disks[2].isWritable = false }
    check("lock not known") { $0.disks[2].isWritable = nil }
    check("failing") { $0.disks[2].isFailing = true }
    check("an older macOS") { $0.containers.append(box([Volume(id: "disk6s1", name: "Preboot", roles: ["Preboot"], used: 0)])) }
    check("a Mac disk of the older format") { $0.disks[2].parts[0].content = "Apple_HFS" }
    check("the same without a list of parts") { $0.disks[2].parts = []; $0.disks[2].scheme = "Apple_HFS" }
    check("Time Machine without a list of parts") { $0.disks[2].parts = []; $0.disks[2].whole = "Backups"; $0.backupVolumes = ["Backups"] }
    check("large blocks") { $0.disks[2].block = 4096 }
    check("block size not known") { $0.disks[2].block = nil }
    check("not known to the kernel") { $0.disks[2].plugged = nil }
    check("too small") { $0.disks[2].size = 2 * gigabyte }
  }

  func testTheSealSeesEveryChange() {
    var i = macbook(); i.disks.append(usb())
    let b = beside(i), s = places(i)[1], one = seal(i, b, size: 64 * gigabyte), two = seal(i, s, size: 0)
    XCTAssertFalse(one.isEmpty); XCTAssertFalse(two.isEmpty)
    XCTAssertEqual(one, seal(i, b, size: 64 * gigabyte)); XCTAssertNotEqual(one, seal(i, b, size: 65 * gigabyte))
    for change in [{ $0.name = "Other" }, { $0.plugged = 9 }, { $0.whole = "x" }, { $0.size += 512 }, { $0.parts[0].name = "FAMILY" }, { $0.parts[0].uuid = "Q" }, { $0.parts = [] }, { $0.isInside = true }] as [(inout Disk) -> Void] {
      var j = i; change(&j.disks[2]); XCTAssertNotEqual(two, seal(j, s, size: 0))
    }
    XCTAssertEqual(seal(i, Place(kind: .stick, target: "disk8", name: "", note: ""), size: 0), "")
  }

  func after(_ i: Inventory, _ size: Int64) -> Inventory {
    var j = i
    j.disks[0].parts[1].size -= size; j.containers[0].size -= size
    for (n, p) in newParts(size).enumerated() { j.disks[0].parts.append(Part(id: "disk0s\(n + 3)", content: "Microsoft Basic Data", name: p.name, size: p.size - 134_217_728, uuid: "N\(n)")) }
    return j
  }
  func testLookingAfterwards() {
    let i = macbook(), p = beside(i)
    for size in [20 * gigabyte, 64 * gigabyte] {
      let good = after(i, size)
      var more = good; more.containers[0].volumes.insert(Volume(id: "disk1s7", name: "Update", roles: ["Update"], used: 0), at: 0)  // macOS makes such ones by itself
      XCTAssertEqual(besideProblems(before: i, after: good, p, size: size), [])
      XCTAssertEqual(besideProblems(before: i, after: more, p, size: size), [])
      XCTAssertNotEqual(besideProblems(before: i, after: i, p, size: size), [])
      XCTAssertNotNil(madeParts(good.disks[0]))
      let wrong: [(inout Inventory) -> Void] = [
        { $0.disks[0].parts[0].size += 512 }, { $0.disks[0].parts.remove(at: 0) }, { $0.disks[0].parts[1].size -= 5 * gigabyte }, { $0.disks[0].parts[1].id = "disk0s9" },
        { $0.containers[0].volumes.removeLast() }, { $0.bootContainer = "disk3" }, { $0.disks[0].parts.removeLast() }, { $0.disks[0].parts[2].content = "Apple_APFS" }, { $0.disks[0].parts[3].uuid = "" }, { $0.disks.removeFirst() },
      ]
      for (n, w) in wrong.enumerated() { var j = good; w(&j); XCTAssertNotEqual(besideProblems(before: i, after: j, p, size: size), [], "\(n)") }
    }
  }

  /// The MacBook with Fortuan OS on it, as its installer leaves the parts.
  func livedIn() -> Inventory {
    var i = macbook(); i.disks[0].parts[1].size -= 64 * gigabyte; i.containers[0].size -= 64 * gigabyte
    i.disks[0].parts += [Part(id: "disk0s3", content: "EFI", name: "FORTUANMAC", size: 2 * gigabyte, uuid: "S", label: "FORTUAN-START"),
      Part(id: "disk0s4", content: "Linux Filesystem", name: "", size: 54 * gigabyte, uuid: "F", label: "Fortuan"),
      Part(id: "disk0s5", content: "Microsoft Basic Data", name: "FORTUANSWAP", size: 8 * gigabyte, uuid: "W")]
    return i
  }
  func remove(_ i: Inventory) -> Place? { places(i).first { $0.kind == .remove } }

  func testRemovingIsOfferedOnlyForFortuansOwnParts() {
    XCTAssertNil(remove(macbook()))
    var i = livedIn()
    XCTAssertNotNil(beside(i).no)
    XCTAssertNil(remove(i)?.no); XCTAssertEqual(remove(i)?.note, "Gives 64 GB back to macOS")
    XCTAssertEqual(remove(i)?.loses, ["FORTUANMAC", "Fortuan OS with its songs and settings", "the shared folder FORTUANSWAP"])
    XCTAssertEqual(fortuanParts(i.disks[0]).map { $0.id }, ["disk0s3", "disk0s4", "disk0s5"])
    // never the Mac's own start part, whatever it is called, and never macOS's
    i.disks[0].parts[0].label = "FORTUAN-START"; i.disks[0].parts[1].name = "FORTUAN"; i.disks[0].parts[1].label = "Fortuan"
    XCTAssertEqual(fortuanParts(i.disks[0]).map { $0.id }, ["disk0s3", "disk0s4", "disk0s5"])
    func check(_ what: String, _ change: (inout Inventory) -> Void) { var j = livedIn(); change(&j); XCTAssertNotNil(remove(j)?.no, what) }
    check("another Linux") { $0.disks[0].parts[3].label = "Ubuntu" }
    check("a Linux part without a name") { $0.disks[0].parts[3].label = "" }
    check("another start part") { $0.disks[0].parts[2].label = "EFI System Partition" }
    check("Windows too") { $0.disks[0].parts.append(Part(id: "disk0s6", content: "Microsoft Basic Data", name: "BOOTCAMP", size: 60 * gigabyte, uuid: "B")) }
    check("a second macOS") { $0.disks[0].parts.append(Part(id: "disk0s6", content: "Apple_APFS", name: "", size: 60 * gigabyte, uuid: "B")) }
    check("no number") { $0.disks[0].parts[3].uuid = "" }
    check("no charger") { $0.onCharger = false }
    check("a backup is running") { $0.backupRunning = true }
    check("FileVault is working") { $0.encrypting = nil }
    // macOS on an outside disk, or a failing disk: not offered at all
    i = livedIn(); i.disks[0].isInside = false; XCTAssertNil(remove(i))
    i = livedIn(); i.disks[0].isFailing = true; XCTAssertNil(remove(i))
    // stopped after all parts were gone: only the room is left
    i = livedIn(); i.disks[0].parts.removeLast(3); XCTAssertNil(remove(i)?.no); XCTAssertEqual(remove(i)?.loses, []); XCTAssertEqual(remove(i)?.name, "Unused room beside macOS")
    // or the list of parts was changed and macOS did not grow into it
    i = macbook(); i.containers[0].size -= 64 * gigabyte; XCTAssertNil(remove(i)?.no); XCTAssertEqual(remove(i)?.note, "Gives 64 GB back to macOS")
    // the plan sees another name in the list of parts
    i = livedIn(); let one = remove(i)!, was = seal(i, one, size: 0); i.disks[0].parts[2].label = "x"; XCTAssertNotEqual(was, seal(i, one, size: 0))
  }

  func testLookingWhileRemoving() {
    let b = livedIn(), p = remove(b)!
    var i = b; i.disks[0].parts.remove(at: 2)
    XCTAssertEqual(removeProblems(before: b, after: i, p, grown: false), [])
    XCTAssertNotEqual(removeProblems(before: b, after: i, p, grown: true), [])  // two are left, and the room
    i.disks[0].parts.removeLast(2); XCTAssertEqual(removeProblems(before: b, after: i, p, grown: false), [])
    XCTAssertEqual(removeProblems(before: b, after: i, p, grown: true), ["macOS did not take all of the room."])
    XCTAssertEqual(removeProblems(before: b, after: macbook(), p, grown: true), [])
    XCTAssertNotEqual(removeProblems(before: b, after: macbook(), p, grown: false), [])  // not before its time
    i = macbook(); i.disks[0].parts.remove(at: 0); XCTAssertNotEqual(removeProblems(before: b, after: i, p, grown: true), [])
    i = macbook(); i.containers[0].volumes.removeLast(); XCTAssertNotEqual(removeProblems(before: b, after: i, p, grown: true), [])
    i = macbook(); i.containers[0].size -= 64 * gigabyte; XCTAssertEqual(removeProblems(before: b, after: i, p, grown: true), ["macOS did not take all of the room."])
    i = macbook(); i.disks[0].plugged = 9; XCTAssertNotEqual(removeProblems(before: b, after: i, p, grown: true), [])
  }
}
