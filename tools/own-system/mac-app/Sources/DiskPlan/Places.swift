// Where Fortuan OS may go. Every rule that says no is here, in one place, and each has a test.
//
// The inside disk: only the container macOS is running from gets smaller, by Apple's own diskutil, and an empty part named
// FORTUAN appears behind it, with a small one that the Mac starts from (FORTUANMAC) and one for files (FORTUANSWAP). An outside disk or a USB stick is erased as a whole.
import Foundation

public let gigabyte: Int64 = 1_000_000_000
public let partName = "FORTUAN"
public let theModel = "MacBookPro14,3"           // the only Mac Fortuan OS has the drivers for
public let leastPart = 12 * gigabyte             // install (system/usr/lib/fortuan-system) refuses less
public let macKeeps = 25 * gigabyte              // free room that macOS keeps, whatever the slider says
public let onTheWay = 4 * gigabyte               // the download and its unpacked files lie on macOS's part for a while
public let leastStick = 3_700_000_000 as Int64   // a stick sold as 4 GB; 32 GB or more is better for songs
public let startName = "FORTUANMAC"              // the part the Mac starts from, filled from Fortuan-OS-MacBook.zip
public let startSize = 2 * gigabyte
public let swapName = "FORTUANSWAP"              // files for both systems
public let swapSize = 8 * gigabyte
public let leastRoom = leastPart + startSize + gigabyte  // beside macOS; diskutil keeps a little between parts

public enum Kind: String { case beside, part, disk, stick, remove }

public struct Place: Equatable {
  public var kind: Kind
  public var target: String      // disk0 for "beside", disk0s3 for a part, disk4 for a whole disk
  public var name: String
  public var note: String        // one short line: what it is, what happens to it
  public var no: String?         // why it cannot be chosen; nil = it can
  public var most: Int64 = 0     // "beside": the largest room that is offered
  public var limit: Int64 = 0    // and what is still allowed when the download has taken its share
  public var loses: [String] = []  // what is on it now and will be erased
}

public func gb(_ b: Int64) -> String {
  b >= 1000 * gigabyte ? String(format: "%.1f TB", Double(b) / 1e12).replacingOccurrences(of: ".0 ", with: " ") : "\(b / gigabyte) GB"
}

/// What must be right before the inside disk is changed. Empty = all fine.
public func insideChecks(_ inv: Inventory) -> [String] {
  var no: [String] = []
  if inv.model != theModel { no.append("Fortuan OS runs on the 15-inch MacBook Pro of 2017. This Mac is another one.") }
  if !inv.onCharger { no.append("Plug in the charger.") }
  if inv.backupRunning != false { no.append(inv.backupRunning == true ? "A backup is running. Wait until it is done." : "Time Machine does not answer. Restart the Mac.") }
  if inv.encrypting != false { no.append(inv.encrypting == true ? "FileVault is still working on this disk. Wait until it is done." : "FileVault does not answer. Restart the Mac.") }
  return no
}

/// The disk macOS runs from, its container and that container's part; nil with a reason when anything about it is unusual.
func insideDisk(_ inv: Inventory, movedIn: Bool = false) -> Result<(disk: Disk, box: Container, part: Part), Reason> {
  guard let b = inv.bootContainer, let box = inv.containers.first(where: { $0.id == b }) else { return .failure("The disk macOS runs from was not found.") }
  guard box.stores.count == 1 else { return .failure("macOS is spread over two disks (Fusion Drive).") }
  let holders = inv.disks.filter { $0.parts.contains { $0.id == box.stores[0] } }
  guard holders.count == 1, let part = holders[0].parts.first(where: { $0.id == box.stores[0] }) else { return .failure("The disk macOS runs from was not found.") }
  let d = holders[0]
  guard d.isInside == true else { return .failure("macOS runs from an outside disk now. Start the Mac from its own disk.") }
  guard d.isVirtual == false, d.isWritable == true else { return .failure("macOS does not let this disk be changed.") }
  guard d.scheme == "GUID_partition_scheme" else { return .failure("This disk has an older list of parts.") }
  guard !d.isFailing else { return .failure("This disk reports that it is failing. Save your files first.") }
  guard d.parts.first?.content == "EFI" else { return .failure("The start part of this Mac is not where it should be.") }
  // once Fortuan OS has moved in, its two parts are of the kinds EFI and Linux
  guard movedIn || (d.parts.filter({ $0.content == "EFI" }).count == 1 && !d.parts.contains { $0.content.hasPrefix("Linux") }) else { return .failure("Fortuan OS or another system is on this disk already.") }
  return .success((d, box, part))
}

public struct Reason: Error, Equatable, ExpressibleByStringLiteral {
  public let text: String
  public init(stringLiteral s: String) { text = s }
}

private func isFortuan(_ p: Part) -> Bool { [partName, "FORTUAN-START", startName, swapName].contains(p.name.uppercased()) }
private func isWindows(_ p: Part) -> Bool { !isFortuan(p) && (p.content == "Microsoft Basic Data" || p.content.hasPrefix("Windows")) }

/// `downloaded`: the files for Fortuan OS are on the disk already, so no room has to be kept for them any more.
public func places(_ inv: Inventory, only: String? = nil, downloaded: Bool = false) -> [Place] {
  var out: [Place] = []

  // 1. beside macOS
  var beside = Place(kind: .beside, target: "", name: "Beside macOS", note: "", no: nil)
  switch insideDisk(inv) {
  case .failure(let why): beside.no = why.text
  case .success(let (d, box, part)):
    beside.target = d.id
    // room: what the container can give, by diskutil's own limit and by what macOS has to keep
    let give = min(box.size - (inv.bootMinimum ?? box.size), box.free - macKeeps)
    beside.limit = max(0, give / gigabyte * gigabyte)
    beside.most = max(0, beside.limit - onTheWay)
    beside.note = "New part, up to \(gb(beside.most))"
    let ours = d.parts.filter(isFortuan)
    if d.parts.contains(where: { isWindows($0) && $0.name.isEmpty }) { beside.no = "There is a part without a name on this disk. Look at it in Disk Utility." }
    else if d.parts.contains(where: isWindows) { beside.no = "Windows is on this disk (Boot Camp)." }
    else if !ours.isEmpty { beside.no = madeParts(d) != nil || ours.contains(where: { $0.name.uppercased() == partName }) ? "Fortuan has its room already." : "The room for Fortuan is not whole. " + giveBack(ours, part) }
    else if d.parts.last(where: { $0.content == "Apple_APFS" })?.id != part.id { beside.no = "This disk is divided in a way the app does not know." }
    else if d.size - d.parts.reduce(0, { $0 + $1.size }) > gigabyte { beside.no = "There is unused room beside macOS. " + giveBack([], part) }
    else if inv.bootMinimum == nil { beside.no = "macOS does not say how much room it can give." }
    else if (downloaded ? beside.limit : beside.most) < leastRoom { beside.no = "Not enough room: \(gb(leastRoom + macKeeps + onTheWay)) have to be free." }
    else if let c = insideChecks(inv).first { beside.no = c }

    // 2. room that was made before. Only the files for the start are missing, or put there once more; without the small part
    // it is shown, not chosen: Fortuan OS moves in by itself, from a stick
    for p in ours where p.name.uppercased() == partName {
      var it = Place(kind: .part, target: p.id, name: p.name, note: "Part for Fortuan, \(gb(p.size))", no: nil)
      if let made = madeParts(d), made.own.id == p.id {
        it.name = "Room for Fortuan"; it.note = "Made before, \(gb(p.size)). Fortuan OS goes in now"
        it.no = insideChecks(inv).first
      }
      else if ours.count > 1 { it.no = "Fortuan is on this disk already." }
      else if p.content != "Microsoft Basic Data" { it.no = "This part has another format." }
      else if p.size < leastPart { it.no = "Too small: \(gb(leastPart)) at least." }
      else { it.no = "Ready. Make a stick: Fortuan OS moves in from it." }
      out.append(it)
    }
  }
  out.insert(beside, at: 0)

  // 3. whole outside disks and sticks
  let bootDisks = Set(inv.containers.filter { $0.id == inv.bootContainer }.flatMap { $0.stores }.compactMap { s in inv.disks.first { $0.parts.contains { $0.id == s } }?.id })
  for d in inv.disks where d.isVirtual != true || d.id == only {
    if let only = only, d.id != only { continue }
    if d.isInside != false && d.id != only { continue }  // inside, or macOS does not say: never offered
    let ids = Set(d.parts.map { $0.id } + [d.id])
    let boxes = inv.containers.filter { !ids.isDisjoint(with: $0.stores) }
    let volumes = boxes.flatMap { $0.volumes }
    let names = (d.whole.isEmpty ? [] : [d.whole]) + d.parts.filter { $0.content != "EFI" && !$0.name.isEmpty }.map { $0.name } + volumes.filter { !$0.roles.contains(where: ["Preboot", "Recovery", "VM", "Update"].contains) }.map { $0.name }
    var it = Place(kind: d.isUSB && d.size < 300 * gigabyte ? .stick : .disk, target: d.id, name: d.name.isEmpty ? d.id : d.name, note: "", no: nil)
    it.note = "\(it.kind == .stick ? "USB stick" : "Outside disk"), \(gb(d.size)), gets erased"
    it.loses = names + d.parts.filter { $0.content != "EFI" && $0.name.isEmpty && !$0.content.hasPrefix("Apple_APFS") }.map { "a part without a name, \(gb($0.size))" }
    // an APFS part whose volumes macOS does not list: nobody can say what is on it
    let listed = Set(inv.containers.flatMap { $0.stores })
    let unread = d.parts.contains { $0.content.hasPrefix("Apple_APFS") && !listed.contains($0.id) } || (d.scheme.hasPrefix("Apple_APFS") && !listed.contains(d.id))
    if bootDisks.contains(d.id) { it.no = "macOS runs from it now." }
    else if boxes.contains(where: { $0.stores.count != 1 }) || d.parts.contains(where: { ["Apple_CoreStorage", "Apple_RAID"].contains($0.content) }) { it.no = "It belongs to a set of disks." }
    else if unread { it.no = "macOS cannot read what is on it." }
    else if volumes.contains(where: { $0.roles.contains("Backup") }) || names.contains(where: { n in inv.backupVolumes.contains(n) || inv.backupVolumes.contains("/Volumes/" + n) }) { it.no = "Your Time Machine backup." }
    else if volumes.contains(where: { !Set($0.roles).isDisjoint(with: ["System", "Preboot", "Recovery", "VM"]) }) { it.no = "macOS is on it." }
    // older backups and copies of a Mac look like any other disk of this format: not known, so not offered
    else if d.scheme == "Apple_HFS" || d.parts.contains(where: { $0.content.hasPrefix("Apple_HFS") }) { it.no = "A Mac disk, maybe a backup. Erase it in Disk Utility if you do not need it." }
    else if d.plugged == nil { it.no = "macOS does not know it well enough. Plug it in again." }
    else if !d.isUSB && d.isVirtual != true { it.no = "Only disks on USB work, not Thunderbolt." }
    else if d.isWritable != true { it.no = "It is locked, or read only." }
    else if d.isFailing { it.no = "It reports that it is failing." }
    else if d.block != 512 { it.no = "The MacBook cannot start from it." }
    else if d.size < leastStick { it.no = "Too small: 4 GB at least." }
    out.append(it)
  }
  if let r = removal(inv) { out.append(r) }
  return out
}

/// Taking Fortuan OS off the inside disk again. A part is Fortuan's only when its kind and its name both say so; one part
/// beside macOS that is neither macOS's nor Fortuan's, and nothing is offered but the reason.
private func removal(_ inv: Inventory) -> Place? {
  guard case .success(let (d, box, mac)) = insideDisk(inv, movedIn: true) else { return nil }
  // free beside macOS, or in macOS's own part but not taken by it yet
  let ours = fortuanParts(d), left = max(0, d.size - d.parts.reduce(0) { $0 + $1.size }) + max(0, mac.size - box.size)
  guard !ours.isEmpty || left > gigabyte else { return nil }
  var it = Place(kind: .remove, target: d.id, name: ours.isEmpty ? "Unused room beside macOS" : "Remove Fortuan OS", note: "Gives \(gb(ours.reduce(0) { $0 + $1.size } + left)) back to macOS", no: nil)
  it.loses = ours.map { p in p.content.hasPrefix("Linux") ? "Fortuan OS with its songs and settings" : p.name.uppercased() == swapName ? "the shared folder FORTUANSWAP" : p.name.isEmpty ? p.label : p.name }
  let others = d.parts.dropFirst().filter { p in p.id != mac.id && !ours.contains(p) }
  if let o = others.first { it.no = "There is another part on this disk, \(o.name.isEmpty ? o.id : o.name). If it is the shared folder under a new name, call it FORTUANSWAP again." }
  else if ours.contains(where: { $0.uuid.isEmpty }) || mac.uuid.isEmpty { it.no = "macOS does not know these parts well enough. Use Disk Utility." }
  else { it.no = insideChecks(inv).first }
  return it
}
/// In the order they go: the part the Mac starts from first, so that a half-removed Fortuan OS is never started.
public func fortuanParts(_ d: Disk) -> [Part] {
  func order(_ p: Part) -> Int? {
    switch (p.content, p.name.uppercased(), p.label) {
    case ("EFI", _, "FORTUAN-START"), ("Microsoft Basic Data", startName, _): return 0
    case ("Microsoft Basic Data", partName, _): return 1
    case (let c, _, "Fortuan") where c.hasPrefix("Linux"): return 1
    case ("Microsoft Basic Data", swapName, _): return 2
    default: return nil
    }
  }
  return d.parts.dropFirst().compactMap { p in order(p).map { ($0, p) } }.sorted { $0.0 < $1.0 }.map { $0.1 }
}
/// While it is removed: the parts that are not Fortuan's have to be there, unchanged. `grown`: at the end, macOS's part has it all.
public func removeProblems(before: Inventory, after: Inventory, _ p: Place, grown: Bool) -> [String] {
  guard case .success(let (a, box, mac)) = insideDisk(before, movedIn: true), let b = after.disk(p.target), b.plugged == a.plugged else { return ["The disk was not found again."] }
  var bad: [String] = []
  let ours = fortuanParts(a)
  for old in a.parts where !ours.contains(old) {
    guard let now = b.parts.first(where: { $0.uuid == old.uuid }), !old.uuid.isEmpty else { bad.append("\(old.name.isEmpty ? old.content : old.name) is missing."); continue }
    if grown && old.id == mac.id { if now.id != old.id || now.content != old.content || now.size < old.size { bad.append("macOS's part is not as planned.") } }
    else if now != old { bad.append("\(old.name.isEmpty ? old.content : old.name) has changed.") }
  }
  if b.parts.contains(where: { n in !a.parts.contains { $0.uuid == n.uuid } }) { bad.append("There is a new part on the disk.") }
  if grown && b.parts.contains(where: { n in ours.contains { $0.uuid == n.uuid } }) { bad.append("A part of Fortuan OS is still there.") }
  if grown, let now = after.containers.first(where: { $0.id == box.id }), let part = b.parts.first(where: { $0.id == mac.id }), part.size - now.size > gigabyte { bad.append("macOS did not take all of the room.") }
  if grown && b.size - b.parts.reduce(0, { $0 + $1.size }) > gigabyte { bad.append("macOS did not take all of the room.") }
  if after.bootContainer != before.bootContainer || !Set(box.volumes.map { $0.id }).isSubset(of: after.containers.first(where: { $0.id == box.id })?.volumes.map { $0.id } ?? []) { bad.append("macOS's volumes are not all there.") }
  return bad
}

/// What was shown, word for word. The part of the app that writes makes it again from the disks as they are then and stops
/// when a single letter differs: another disk behind the same number, a new part, another size.
public func seal(_ inv: Inventory, _ p: Place, size: Int64) -> String {
  let whole = p.kind == .part ? inv.disks.first { $0.parts.contains { $0.id == p.target } } : inv.disk(p.target)
  guard let d = whole else { return "" }
  let parts = d.parts.map { "\($0.id)|\($0.content)|\($0.name)|\($0.size)|\($0.uuid)|\($0.label)" }
  return (["\(p.kind.rawValue) \(p.target) \(size)", "\(d.id)|\(d.plugged.map { String($0) } ?? "?")|\(d.whole)|\(d.name)|\(d.size)|\(d.scheme)|\(d.isInside.map(String.init) ?? "?")"] + parts + ["loses " + p.loses.joined(separator: "|")]).joined(separator: "\n")
}

/// The parts that go behind macOS's, in this order: the one the Mac starts from, Fortuan's own, and from 32 GB on one for files
/// that macOS and Fortuan both read.
public func newParts(_ size: Int64) -> [(name: String, format: String, size: Int64)] {
  let swap = size >= 32 * gigabyte ? swapSize : 0
  return [(startName, "FAT32", startSize), (partName, "FAT32", size - startSize - swap)] + (swap > 0 ? [(swapName, "ExFAT", swap)] : [])
}

public let backWords = "To give it back, in Terminal: "
/// How the room goes back to macOS, for someone in Terminal: first the parts that Fortuan made, then macOS's own takes it all.
public func giveBack(_ parts: [Part], _ mac: Part) -> String {
  (parts.isEmpty ? "" : "What is in \(parts.map { $0.name.isEmpty ? $0.id : $0.name }.joined(separator: ", ")) gets erased then: copy what you want to keep first. ") + backWords + (parts.map { "sudo diskutil eraseVolume free free \($0.id)" } + ["sudo diskutil apfs resizeContainer \(mac.id) 0"]).joined(separator: " && ")
}
/// The same after `beside` stopped: only parts that were not there before, also one that did not get its name yet.
public func giveBack(before: Inventory, after: Inventory, _ p: Place) -> String {
  guard let a = before.disk(p.target), let b = after.disk(p.target), case .success(let (_, _, part)) = insideDisk(before) else { return "" }
  return giveBack(b.parts.filter { n in !a.parts.contains { $0.uuid == n.uuid } }, part)
}

/// Apple's own call that makes room: the container gets smaller, and the new empty parts take what came free.
public func besideCommand(_ inv: Inventory, _ p: Place, size: Int64) throws -> [String] {
  guard p.kind == .beside, p.no == nil, case .success(let (_, box, part)) = insideDisk(inv) else { throw Reason(stringLiteral: p.no ?? "This place cannot be used.") }
  guard size >= leastRoom, size <= p.limit else { throw Reason("The size does not fit.") }
  // in whole 4096-byte blocks; the last part takes everything that is left ("0b")
  let left = (box.size - size) / 4096 * 4096, new = newParts(size)
  return ["apfs", "resizeContainer", part.id, "\(left)b"] + new.enumerated().flatMap { [$0.element.format, $0.element.name, $0.offset == new.count - 1 ? "0b" : "\($0.element.size / 4096 * 4096)b"] }
}

/// After the call: is everything else as it was? Returns what is wrong; empty = fine.
public func besideProblems(before: Inventory, after: Inventory, _ p: Place, size: Int64) -> [String] {
  guard let a = before.disk(p.target), let b = after.disk(p.target), case .success(let (_, box, part)) = insideDisk(before) else { return ["The disk was not found again."] }
  var bad: [String] = []
  for old in a.parts {
    let label = old.name.isEmpty ? old.content : old.name
    guard !old.uuid.isEmpty, let now = b.parts.first(where: { $0.uuid == old.uuid }) else { bad.append("\(label) is missing."); continue }
    if old.id == part.id {
      if now.id != old.id || now.content != old.content || now.size >= old.size || now.size < old.size - size - gigabyte { bad.append("macOS's part is not as planned.") }
    } else if now != old { bad.append("\(label) has changed.") }
  }
  let new = b.parts.filter { n in !a.parts.contains { $0.uuid == n.uuid } }, want = newParts(size)
  if new.map({ $0.name.uppercased() }) != want.map({ $0.name }) || new.contains(where: { $0.content != "Microsoft Basic Data" || $0.uuid.isEmpty }) { bad.append("The new parts are not as planned.") }
  else if zip(new, want).contains(where: { abs($0.size - $1.size) > gigabyte }) { bad.append("The new parts have another size than planned.") }
  if after.bootContainer != before.bootContainer || !Set(box.volumes.map { $0.id }).isSubset(of: after.containers.first(where: { $0.id == box.id })?.volumes.map { $0.id } ?? []) { bad.append("macOS's volumes are not all there.") }
  return bad
}

/// The two parts that `beside` made, both still as macOS made them. Fortuan OS changes their kind when it moves in, so a disk
/// it lives on already has none.
public func madeParts(_ d: Disk) -> (start: Part, own: Part)? {
  let s = d.parts.filter { $0.name.uppercased() == startName }, o = d.parts.filter { $0.name.uppercased() == partName }
  guard s.count == 1, o.count == 1, s[0].content == "Microsoft Basic Data", o[0].content == "Microsoft Basic Data", !s[0].uuid.isEmpty, !o[0].uuid.isEmpty,
        abs(s[0].size - startSize) < gigabyte / 2, o[0].size >= leastPart else { return nil }
  return (s[0], o[0])
}
