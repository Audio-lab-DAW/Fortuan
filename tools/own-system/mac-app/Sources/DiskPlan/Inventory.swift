// What macOS says about the disks of this Mac, read from diskutil's property lists. Reading only.
// A value that is missing stays missing (nil): the rules in Places.swift treat "not known" as "not allowed".
import Foundation

public struct Part: Equatable {
  public var id: String          // disk0s2
  public var content: String     // Apple_APFS, EFI, Microsoft Basic Data ...
  public var name: String
  public var size: Int64
  public var uuid: String
}

public struct Volume: Equatable {
  public var id: String
  public var name: String
  public var roles: [String]
  public var used: Int64
}

public struct Container: Equatable {
  public var id: String          // disk1
  public var stores: [String]    // disk0s2; two of them = a Fusion drive
  public var size: Int64
  public var free: Int64
  public var volumes: [Volume]
}

public struct Disk: Equatable {
  public var id: String          // disk0
  public var name: String        // APPLE SSD SM0512L, Samsung T7
  public var size: Int64
  public var scheme: String      // GUID_partition_scheme
  public var isInside: Bool?     // nil: macOS did not say
  public var isVirtual: Bool?    // a disk image, or the disk inside an APFS container
  public var isWritable: Bool?
  public var isUSB: Bool
  public var isFailing: Bool     // SMART
  public var parts: [Part]
}

public struct Inventory: Equatable {
  public var model = ""              // MacBookPro14,3
  public var disks: [Disk] = []
  public var containers: [Container] = []
  public var bootContainer: String?  // the container macOS is running from
  public var bootMinimum: Int64?     // diskutil's own limit: the container cannot get smaller than this
  public var onCharger = false
  public var backupRunning: Bool?
  public var encrypting: Bool?       // FileVault is being switched on or off right now
  public var backupVolumes: [String] = []  // device ids and names of Time Machine's disks

  public init() {}
  public func disk(_ id: String) -> Disk? { disks.first { $0.id == id } }
}

/// diskutil's own answer to "how small can this container get"; the more careful of its two numbers.
public func leastSize(of container: String, _ ask: (String, [String]) -> Data?) -> Int64? {
  guard let l = ask("/usr/sbin/diskutil", ["apfs", "resizeContainer", container, "limits", "-plist"]).flatMap(dict) else { return nil }
  return [int(l["MinimumSizePreferred"]), int(l["MinimumSizeNoGuard"])].compactMap { $0 }.max()
}

typealias Dict = [String: Any]
private func dict(_ d: Data) -> Dict? { (try? PropertyListSerialization.propertyList(from: d, options: [], format: nil)) as? Dict }
private func int(_ v: Any?) -> Int64? { (v as? NSNumber)?.int64Value ?? (v as? Int).map(Int64.init) ?? (v as? UInt64).flatMap(Int64.init(exactly:)) }
private func flag(_ v: Any?) -> Bool? { (v as? Bool) ?? (v as? NSNumber)?.boolValue }

public struct Unreadable: Error, Equatable { public let what: String }

/// Reads everything through `ask` (a program and its arguments; nil when it failed), so tests can answer instead of a Mac.
public func readInventory(_ ask: (String, [String]) -> Data?) throws -> Inventory {
  let du = "/usr/sbin/diskutil"
  func text(_ p: String, _ a: [String]) -> String? { ask(p, a).flatMap { String(data: $0, encoding: .utf8) } }
  var inv = Inventory()
  inv.model = (text("/usr/sbin/sysctl", ["-n", "hw.model"]) ?? "").trimmingCharacters(in: .whitespacesAndNewlines)

  guard let list = ask(du, ["list", "-plist"]).flatMap(dict), let all = list["AllDisksAndPartitions"] as? [Dict] else { throw Unreadable(what: "the list of disks") }
  for d in all {
    guard let id = d["DeviceIdentifier"] as? String else { throw Unreadable(what: "a disk without a name") }
    guard let i = ask(du, ["info", "-plist", id]).flatMap(dict) else { continue }  // unplugged a moment ago
    guard let size = int(i["TotalSize"]) ?? int(i["Size"]) else { continue }
    let parts = try (d["Partitions"] as? [Dict] ?? []).map { p -> Part in
      guard let pid = p["DeviceIdentifier"] as? String, let ps = int(p["Size"]) else { throw Unreadable(what: "a part of \(id)") }
      return Part(id: pid, content: p["Content"] as? String ?? "", name: p["VolumeName"] as? String ?? "", size: ps, uuid: p["DiskUUID"] as? String ?? "")
    }
    let kind = i["VirtualOrPhysical"] as? String
    inv.disks.append(Disk(
      id: id, name: (i["MediaName"] as? String ?? "").trimmingCharacters(in: .whitespaces), size: size, scheme: d["Content"] as? String ?? "",
      isInside: flag(i["Internal"]), isVirtual: kind == "Physical" ? false : kind == "Virtual" || i["BusProtocol"] as? String == "Disk Image" ? true : nil,
      isWritable: flag(i["WritableMedia"]), isUSB: i["BusProtocol"] as? String == "USB",
      isFailing: (i["SMARTStatus"] as? String).map { $0.lowercased().contains("fail") } ?? false, parts: parts))
  }

  guard let apfs = ask(du, ["apfs", "list", "-plist"]).flatMap(dict), let cs = apfs["Containers"] as? [Dict] else { throw Unreadable(what: "the APFS containers") }
  for c in cs {
    guard let id = c["ContainerReference"] as? String, let size = int(c["CapacityCeiling"]), let free = int(c["CapacityFree"]) else { throw Unreadable(what: "an APFS container") }
    inv.containers.append(Container(
      id: id, stores: (c["PhysicalStores"] as? [Dict] ?? []).compactMap { $0["DeviceIdentifier"] as? String }, size: size, free: free,
      volumes: (c["Volumes"] as? [Dict] ?? []).map {
        Volume(id: $0["DeviceIdentifier"] as? String ?? "", name: $0["Name"] as? String ?? "", roles: $0["Roles"] as? [String] ?? [], used: int($0["CapacityInUse"]) ?? 0)
      }))
  }

  if let root = ask(du, ["info", "-plist", "/"]).flatMap(dict) { inv.bootContainer = root["APFSContainerReference"] as? String }
  inv.bootMinimum = inv.bootContainer.flatMap { leastSize(of: $0, ask) }
  inv.onCharger = text("/usr/bin/pmset", ["-g", "batt"])?.contains("'AC Power'") ?? false
  inv.backupRunning = text("/usr/bin/tmutil", ["status"]).flatMap { $0.contains("Running = 1") ? true : $0.contains("Running = 0") ? false : nil }
  inv.encrypting = text("/usr/bin/fdesetup", ["status"]).map { $0.lowercased().contains("in progress") }
  if let t = ask("/usr/bin/tmutil", ["destinationinfo", "-X"]).flatMap(dict) {
    for d in t["Destinations"] as? [Dict] ?? [] {
      inv.backupVolumes += [d["Name"] as? String, d["MountPoint"] as? String].compactMap { $0 }
    }
  }
  return inv
}
