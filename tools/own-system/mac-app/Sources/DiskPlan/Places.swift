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
    let ours = d.parts.filter(isFortuan), half = halfway(inv)
    if let h = half { beside.no = h.whole ? "Fortuan has its room already." : h.old ? "macOS cannot open the part FORTUAN now. Restart the Mac. If that does not help and nothing in it is needed, erase it in Disk Utility: name FORTUAN, format MS-DOS (FAT)." : "The room for Fortuan is not whole. " + giveBack(h.parts, part) }
    else if d.parts.contains(where: { isWindows($0) && $0.name.isEmpty }) { beside.no = "There is a part without a name on this disk. Look at it in Disk Utility." }
    else if d.parts.contains(where: isWindows) { beside.no = "Windows is on this disk (Boot Camp)." }
    else if !ours.isEmpty { beside.no = madeParts(d) != nil || ours.contains(where: { $0.name.uppercased() == partName }) ? "Fortuan has its room already." : "The room for Fortuan is not whole. " + giveBack(ours, part) }
    else if d.parts.last(where: { $0.content == "Apple_APFS" })?.id != part.id { beside.no = "This disk is divided in a way the app does not know." }
    else if d.size - d.parts.reduce(0, { $0 + $1.size }) > gigabyte { beside.no = "There is unused room beside macOS. " + giveBack([], part) }
    else if inv.bootMinimum == nil { beside.no = "macOS does not say how much room it can give." }
    else if (downloaded ? beside.limit : beside.most) < leastRoom { beside.no = "Not enough room: \(gb(leastRoom + macKeeps + onTheWay)) have to be free." }
    else if let c = insideChecks(inv).first { beside.no = c }

    // 2. room that was made before. Only the files for the start are missing, or put there once more; without the small part
    // it is shown, not chosen: Fortuan OS moves in by itself, from a stick
    if let h = half, h.whole { out.append(Place(kind: .part, target: h.parts[0].id, name: "Room for Fortuan", note: "Not finished, \(gb(h.parts.reduce(0) { $0 + $1.size })). Fortuan OS goes in now", no: insideChecks(inv).first)) }
    for p in ours where half == nil && p.name.uppercased() == partName {
      var it = Place(kind: .part, target: p.id, name: p.name, note: "Part for Fortuan, \(gb(p.size))", no: nil)
      if let made = madeParts(d), made.own.id == p.id {
        it.name = "Room for Fortuan"; it.note = "Made before, \(gb(p.size)). Fortuan OS goes in now"
        it.no = insideChecks(inv).first
      }
      else if ours.count > 1 { it.no = "Fortuan is on this disk already." }
      else if p.content != "Microsoft Basic Data" && p.content != "Apple_HFS" { it.no = "This part has another format. Erase it in Disk Utility as MS-DOS (FAT)." }
      else if p.size < leastPart { it.no = "Too small: \(gb(leastPart)) at least." }
      else if p.size < leastRoom { it.no = "Too small: \(gb(leastRoom)) at least." }
      else if d.parts.contains(where: isWindows) { it.no = "Windows is on this disk (Boot Camp)." }
      else if d.parts.last?.id != p.id { it.no = "There is another part behind it. Use Disk Utility." }
      else if p.uuid.isEmpty { it.no = "macOS does not know this part well enough. Use Disk Utility." }
      // made by hand in Disk Utility: it is erased and split where it lies, macOS's part is not touched. The person agrees to that first
      else { it.name = "The part FORTUAN"; it.note = "On this disk already, \(gb(p.size)), gets erased"; it.loses = ["everything in the part FORTUAN"]; it.no = insideChecks(inv).first }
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

/// The first step with a part FORTUAN that somebody made by hand, after the person agreed: it gets a new, empty format, whatever
/// it had. So nothing has to be looked for in it, and dividing always starts from the same thing.
public func emptyCommand(_ inv: Inventory, _ p: Place) throws -> [String] {
  guard p.kind == .part, p.no == nil, !p.loses.isEmpty, case .success(let (d, _, mac)) = insideDisk(inv), let own = d.parts.first(where: { $0.id == p.target }), own.id != mac.id, d.parts.last == own,
        own.name.uppercased() == partName, ["Microsoft Basic Data", "Apple_HFS"].contains(own.content), !own.uuid.isEmpty, own.size >= leastRoom, d.parts.filter(isFortuan) == [own] else { throw Reason(stringLiteral: p.no ?? "This part cannot be used.") }
  return ["eraseVolume", "FAT32", partName, own.id]
}
/// The part as it is now, if nothing but it has changed. macOS can give it another number (disk0s4 for disk0s3) and a slightly
/// other size when its kind changes, seen with a Mac OS Extended part: it is the one part that is not among the others.
public func onlyItChanged(before: Inventory, after: Inventory, _ p: Place) -> Part? {
  guard case .success(let (a, box, _)) = insideDisk(before), let own = a.parts.first(where: { $0.id == p.target }), let b = after.disk(a.id), b.plugged == a.plugged, b.size == a.size, b.parts.count == a.parts.count,
        case let others = a.parts.filter({ $0 != own }), others.count == a.parts.count - 1, Array(b.parts.dropLast()) == others, let now = b.parts.last, !others.contains(where: { $0.id == now.id }), abs(now.size - own.size) < gigabyte,
        after.bootContainer == before.bootContainer, let c = after.containers.first(where: { $0.id == box.id }), c.stores == box.stores, c.size == box.size else { return nil }
  return now
}
/// After it: only that part may have changed. Then the place as it is now, or nil.
public func emptied(before: Inventory, after: Inventory, _ p: Place) -> Place? {
  guard let now = onlyItChanged(before: before, after: after, p), now.content == "Microsoft Basic Data", now.name.uppercased() == partName else { return nil }
  return places(after, downloaded: true).first { $0.kind == .part && $0.target == now.id && $0.no == nil && !$0.loses.isEmpty }
}

/// A part FORTUAN that somebody made by hand: Apple's own call that divides this one part into the same parts that `beside`
/// makes. It is given nothing but that part's name, so macOS's part and the start part cannot be meant.
public func splitCommand(_ inv: Inventory, _ p: Place) throws -> [String] {
  guard p.kind == .part, p.no == nil, case .success(let (d, _, mac)) = insideDisk(inv), let own = d.parts.first(where: { $0.id == p.target }), own.id != mac.id, d.parts.last == own,
        own.name.uppercased() == partName, own.content == "Microsoft Basic Data", !own.uuid.isEmpty, own.size >= leastRoom, d.parts.filter(isFortuan) == [own] else { throw Reason(stringLiteral: p.no ?? "This part cannot be used.") }
  let new = newParts(own.size)
  return ["splitPartition", own.id, "\(new.count)"] + new.enumerated().flatMap { [$0.element.format, $0.element.name, $0.offset == new.count - 1 ? "R" : "\($0.element.size / 4096 * 4096)b"] }
}
/// After it: the part is gone, the new ones are there, and every other part and every volume of macOS is exactly as before.
public func splitProblems(before: Inventory, after: Inventory, _ p: Place) -> [String] {
  guard case .success(let (a, box, _)) = insideDisk(before), let own = a.parts.first(where: { $0.id == p.target }), let b = after.disk(a.id), b.plugged == a.plugged, b.size == a.size else { return ["The disk was not found again."] }
  var bad: [String] = []
  for old in a.parts where old != own && !b.parts.contains(old) { bad.append("\(old.name.isEmpty ? old.content : old.name) has changed.") }
  // the first new part may keep the number of the one that was divided; what tells them apart is their size and name
  let rest = a.parts.filter { $0 != own }, new = b.parts.filter { n in !rest.contains { $0.uuid == n.uuid } }, want = newParts(own.size)
  if b.parts.contains(own) || new.count != want.count || new.dropFirst().contains(where: { $0.uuid == own.uuid }) || Set(new.map { $0.uuid }).count != new.count { bad.append("The part was not divided.") }
  if new.map({ $0.name.uppercased() }) != want.map({ $0.name }) || new.contains(where: { $0.content != "Microsoft Basic Data" || $0.uuid.isEmpty }) { bad.append("The new parts are not as planned.") }
  else if zip(new, want).contains(where: { abs($0.size - $1.size) > gigabyte }) { bad.append("The new parts have another size than planned.") }
  if after.bootContainer != before.bootContainer { bad.append("macOS is not where it was.") }
  if let now = after.containers.first(where: { $0.id == box.id }), now.stores == box.stores, now.size == box.size, Set(box.volumes.map { $0.id }).isSubset(of: now.volumes.map { $0.id }) {} else { bad.append("macOS's volumes are not all there.") }
  return bad
}

/// Dividing was cut off (the power failed). Right before it, `fill` wrote down Fortuan's part and all others: whatever lies on the
/// disk beside those others now is what became of that part. It was empty then; whether it still is, `fill` has to look at again.
/// `whole`: the three new parts are all in the list and some only lack their format, so the app can go on by itself.
public struct Halfway: Equatable { public var parts: [Part]; public var whole: Bool; public var old: Bool }  // old: it was never divided
public func recordText(_ d: Disk, own: Part) -> String {
  (["disk \(d.size) \(own.uuid) \(own.size)"] + d.parts.filter { $0 != own }.map { "part \($0.id) \($0.uuid) \($0.size)" }).joined(separator: "\n") + "\nend\n"
}
public func halfway(_ inv: Inventory) -> Halfway? {
  let lines = inv.record.split(separator: "\n").map { $0.split(separator: " ").map(String.init) }
  guard case .success(let (d, _, mac)) = insideDisk(inv), lines.count >= 4, lines.last == ["end"], let head = lines.first, head.count == 4, head[0] == "disk", Int64(head[1]) == d.size, let size = Int64(head[3]) else { return nil }
  let others = lines.dropFirst().dropLast()
  var known: [Part] = []
  for o in others {
    guard o.count == 4, o[0] == "part", let p = d.parts.first(where: { $0.id == o[1] && $0.uuid == o[2] && String($0.size) == o[3] }) else { return nil }
    known.append(p)
  }
  let left = d.parts.filter { !known.contains($0) }
  let want = newParts(size)
  // the first one begins where the old part began, so macOS can still read the old name there
  func oldName(_ p: Part) -> Bool { left.count == want.count && p == left[0] && p.name.uppercased() == partName && abs(p.size - startSize) < gigabyte }
  // a name of its own on every part: nothing is unfinished, and it may be somebody's by now
  guard known.contains(mac), !left.isEmpty, left.contains(where: { $0.name.isEmpty || oldName($0) }), left.allSatisfy({ $0.content == "Microsoft Basic Data" && !$0.uuid.isEmpty }), left.reduce(0, { $0 + $1.size }) <= size else { return nil }
  let whole = left.count == want.count && zip(left, want).allSatisfy { ($0.name.isEmpty || $0.name.uppercased() == $1.name) && abs($0.size - $1.size) < gigabyte || oldName($0) }
  return Halfway(parts: left, whole: whole, old: left.count == 1 && left[0].uuid == head[2] && left[0].size == size)
}
/// Apple's own calls that give the parts without a format theirs. A part that has its name already is never erased.
public func finishCommands(_ h: Halfway) -> [(part: Part, command: [String])] {
  guard h.whole else { return [] }
  let want = [("FAT32", startName), ("FAT32", partName), ("ExFAT", swapName)]
  return zip(h.parts, want).filter { $0.name.uppercased() != $1.1 }.map { ($0, ["eraseVolume", $1.0, $1.1, $0.id]) }
}

/// What the first 4096 bytes of a part say about it. `rest`: the beginning of the old, larger part, which no longer fits.
public enum Begins { case nothing, rest, format }
public func begins(_ b: [UInt8], size: Int64) -> Begins {
  guard b.count >= 4096 else { return .format }  // not known counts as something
  func text(_ at: Int, _ s: String) -> Bool { Array(b[at..<at + s.utf8.count]) == Array(s.utf8) }
  func number(_ at: Int, _ n: Int) -> Int64 { (0..<n).reduce(0) { $0 | Int64(b[at + $1]) << (8 * Int64($1)) } }
  if text(3, "EXFAT   ") { let shift = b[108]; return shift <= 12 && number(72, 6) << Int64(shift) > size ? .rest : .format }
  if b[510] == 0x55 && b[511] == 0xaa {
    if text(82, "FAT32") { return number(11, 2) * number(32, 4) > size ? .rest : .format }
    return .format
  }
  if text(3, "NTFS") || text(32, "NXSB") || text(1024, "H+") || text(1024, "HX") || (b[1080] == 0x53 && b[1081] == 0xef) { return .format }
  return .nothing
}

/// Does the first block (4 entries of an older list of parts, for Windows) name nothing but "this disk has a newer list"?
/// The system's installer refuses any other disk.
public func isPlain(_ block: [UInt8]) -> Bool {
  guard block.count >= 512 else { return false }
  let kinds: [UInt8] = [block[450], block[466], block[482], block[498]]
  return kinds.filter { $0 != 0 } == [0xee]
}

/// The two parts that `beside` made, both still as macOS made them. Fortuan OS changes their kind when it moves in, so a disk
/// it lives on already has none.
public func madeParts(_ d: Disk) -> (start: Part, own: Part)? {
  let s = d.parts.filter { $0.name.uppercased() == startName }, o = d.parts.filter { $0.name.uppercased() == partName }
  guard s.count == 1, o.count == 1, s[0].content == "Microsoft Basic Data", o[0].content == "Microsoft Basic Data", !s[0].uuid.isEmpty, !o[0].uuid.isEmpty,
        abs(s[0].size - startSize) < gigabyte / 2, o[0].size >= leastPart else { return nil }
  return (s[0], o[0])
}
