// What happens behind the window: reading the disks, the download, and starting fortuan-os-disk as administrator.
// This program itself never opens a disk.
import AppKit
import CryptoKit
import DiskPlan
import Foundation

enum Page: Int, CaseIterable { case welcome, checks, place, room, ready, work, done }

struct Check: Identifiable { let id: Int; let text: String; let fine: Bool }

final class Work: NSObject, ObservableObject, URLSessionDownloadDelegate {
  static let releases = "https://api.github.com/repos/Fortuan-Audio/Fortuan/releases?per_page=50"
  static let disk = "/Library/Application Support/Fortuan OS/fortuan-os-disk"
  static let image = "Fortuan-OS-MacBook.img.xz"  // for a whole disk or stick
  static let files = "Fortuan-OS-MacBook.zip"     // for the room beside macOS

  @Published var page = Page.welcome
  @Published var reading = false
  @Published var places: [Place] = []
  @Published var chosen: Place?
  @Published var checks: [Check] = []
  @Published var backup = false          // the person says there is a backup
  @Published var erase = false           // the person agrees to erase the disk
  @Published var size = 64.0             // GB, beside macOS
  @Published var step = ""
  @Published var part = 0.0
  @Published var failed: String?
  private var inventory = Inventory()
  private var plan = ""
  private var kept: (name: String, file: URL, sha: String)?  // downloaded and not used yet
  private var session: URLSession!
  private var got: ((Result<URL, Error>) -> Void)?
  private var timer: Timer?

  override init() { super.init(); session = URLSession(configuration: .ephemeral, delegate: self, delegateQueue: nil) }

  var wipes: Bool { chosen?.kind == .stick || chosen?.kind == .disk || (chosen?.kind == .part && chosen?.loses.isEmpty == false) }
  var removes: Bool { chosen?.kind == .remove }
  var rightMac: Bool { inventory.model == theModel }
  var bytes: Int64 { chosen?.kind == .beside ? Int64(size) * gigabyte : 0 }
  var most: Double { Double((chosen?.most ?? 0) / gigabyte) }
  var macSize: Double { Double((inventory.containers.first { $0.id == inventory.bootContainer }?.size ?? 0) / gigabyte) }
  var macFree: Double { Double((inventory.containers.first { $0.id == inventory.bootContainer }?.free ?? 0) / gigabyte) }

  static func ask(_ program: String, _ args: [String]) -> Data? {
    let p = Process(), out = Pipe()
    p.executableURL = URL(fileURLWithPath: program); p.arguments = args
    p.standardOutput = out; p.standardError = FileHandle.nullDevice; p.standardInput = FileHandle.nullDevice
    guard (try? p.run()) != nil else { return nil }
    let d = out.fileHandleForReading.readDataToEndOfFile(); p.waitUntilExit()
    return p.terminationStatus == 0 ? d : nil
  }

  /// Reads the disks again; a chosen place that is gone or not allowed any more is let go.
  func look() {
    if reading { return }
    reading = true
    DispatchQueue.global().async {
      let r = Result { try readInventory(Work.ask, plugged: plugged, label: label) }
      DispatchQueue.main.async {
        self.reading = false
        switch r {
        case .failure: self.places = []; self.chosen = nil; self.erase = false; self.checks = [Check(id: 0, text: "macOS did not tell its disks. Restart the Mac.", fine: false)]
        case .success(let inv):
          let old = self.chosen.map { seal(self.inventory, $0, size: 0) }
          self.inventory = inv; self.places = DiskPlan.places(inv)
          // the choice stays only for the very same disk with the very same parts, and "Erase" is asked again every time
          self.chosen = self.places.first { $0.kind == self.chosen?.kind && $0.target == self.chosen?.target && $0.no == nil && seal(inv, $0, size: 0) == old }
          self.erase = false
          self.makeChecks()
        }
      }
    }
  }
  private func makeChecks() {
    let i = inventory
    let lines: [(String, String, Bool)] = [
      ("MacBook Pro 15-inch, 2017", "Not a MacBook Pro 15-inch of 2017: only a stick or an outside disk", rightMac),
      ("Charger is connected", "Connect the charger", i.onCharger),
      ("No backup is running", "A backup is running, or Time Machine does not answer", i.backupRunning == false),
      ("FileVault is ready", "FileVault is still working, or does not answer", i.encrypting == false),
    ]
    checks = lines.enumerated().map { Check(id: $0.offset, text: $0.element.2 ? $0.element.0 : $0.element.1, fine: $0.element.2) }
  }

  func choose(_ p: Place) {
    guard p.no == nil else { return }
    chosen = p; erase = false
    if p.kind == .beside { size = min(max(size, Double(leastRoom / gigabyte)), Double(p.most / gigabyte)) }
  }

  var pages: [Page] { Page.allCases.filter { $0 != .room || chosen?.kind == .beside } }
  func move(_ by: Int) {
    guard let i = pages.firstIndex(of: page), pages.indices.contains(i + by) else { return }
    page = pages[i + by]
    erase = false
    if page == .checks || page == .place { look() }
  }
  var canGo: Bool {
    switch page {
    case .welcome: return true
    case .checks: return backup && !reading && !places.isEmpty  // what is not fine greys the MacBook's own disk on the next page
    case .place: return chosen != nil && !reading
    case .room: return size >= Double(leastRoom / gigabyte) && size <= most
    case .ready: return !(wipes || removes) || erase
    case .work, .done: return false
    }
  }

  #if TRIAL
  static func trialPages(_ w: Work) -> [(String, () -> Void)] {
    var i = Inventory()
    i.model = theModel; i.onCharger = true; i.backupRunning = false; i.encrypting = false; i.bootContainer = "disk1"; i.bootMinimum = 280 * gigabyte
    func usb(_ id: String, _ name: String, _ gb: Int64, _ part: String) -> Disk {
      Disk(id: id, name: name, size: gb * gigabyte, scheme: "GUID_partition_scheme", isInside: false, isVirtual: false, isWritable: true, isUSB: true, isFailing: false, plugged: 1, parts: [Part(id: id + "s1", content: "Microsoft Basic Data", name: part, size: gb * gigabyte, uuid: id)])
    }
    i.disks = [Disk(id: "disk0", name: "APPLE SSD", size: 500 * gigabyte, scheme: "GUID_partition_scheme", isInside: true, isVirtual: false, isWritable: true, isUSB: false, isFailing: false, plugged: 1, parts: [
      Part(id: "disk0s1", content: "EFI", name: "EFI", size: 300_000_000, uuid: "E"), Part(id: "disk0s2", content: "Apple_APFS", name: "", size: 499 * gigabyte, uuid: "A")]),
      usb("disk4", "SanDisk Ultra", 32, "PHOTOS"), usb("disk5", "Samsung T7", 1000, "WORK"), usb("disk6", "LaCie", 2000, "Backup")]
    i.containers = [Container(id: "disk1", stores: ["disk0s2"], size: 499 * gigabyte, free: 237 * gigabyte, volumes: [])]
    i.backupVolumes = ["Backup"]
    func set(_ p: Page, _ more: @escaping () -> Void = {}) -> () -> Void { { w.failed = nil; w.page = p; more() } }
    return [
      ("1-welcome", set(.welcome) { w.inventory = i; w.places = DiskPlan.places(i); w.makeChecks(); w.backup = true }), ("2-checks", set(.checks)),
      ("3-where", set(.place) { w.choose(w.places[0]) }), ("4-room", set(.room) { w.size = 64 }), ("5-ready", set(.ready)),
      ("6-erase", set(.ready) { w.choose(w.places[1]) }), ("7-work", set(.work) { w.step = "Writing Fortuan OS"; w.part = 0.55 }),
      ("8-stopped", set(.work) { w.failed = "The stick gave back something else than was written. It is probably worn out. Take another one." }), ("9-done", set(.done)), ("10-done-beside", set(.done) { w.choose(w.places[0]) }),
      ("11-where-given", set(.place) {
        var j = i; j.disks[0].parts[1].size = 399 * gigabyte; j.disks[0].parts.append(Part(id: "disk0s3", content: "Microsoft Basic Data", name: "FORTUAN", size: 100 * gigabyte, uuid: "F"))
        w.inventory = j; w.places = DiskPlan.places(j); w.choose(w.places[1])
      }), ("12-ready-given", set(.ready) { w.erase = true }),
      ("13-where-again", set(.place) {
        var j = i; j.disks[0].parts[1].size = 435 * gigabyte
        j.disks[0].parts += [Part(id: "disk0s3", content: "EFI", name: "FORTUANMAC", size: 2 * gigabyte, uuid: "S", label: "FORTUAN-START"),
          Part(id: "disk0s4", content: "Linux Filesystem", name: "", size: 54 * gigabyte, uuid: "F", label: "Fortuan"), Part(id: "disk0s5", content: "Microsoft Basic Data", name: "FORTUANSWAP", size: 8 * gigabyte, uuid: "W")]
        w.inventory = j; w.places = DiskPlan.places(j); w.choose(w.places.last!)
      }), ("14-remove", set(.ready)), ("15-removed", set(.done)),
    ]
  }
  #endif

  // MARK: the work

  func start() {
    guard let p = chosen else { return }
    let s = seal(inventory, p, size: bytes)
    plan = String(SHA256.hash(data: Data(s.utf8)).map { String(format: "%02x", $0) }.joined().prefix(24))
    failed = nil; page = .work; step = "Starting"; part = 0
    if p.kind == .remove { return run(["remove", p.target, plan]) }
    download(chosen?.kind == .stick || chosen?.kind == .disk ? Work.image : Work.files) { [weak self] r in
      guard let self = self else { return }
      switch r {
      case .failure(let e): self.fail("The download stopped. \(e.localizedDescription) Nothing was changed.")
      case .success(let (file, sha)):
        switch p.kind {
        case .beside: self.run(["beside", p.target, "\(self.bytes)", file.path, sha, self.plan])
        case .part: self.run(["fill", p.target, file.path, sha, self.plan])
        case .disk, .stick: self.run(["write", p.target, file.path, sha, self.plan])
        case .remove: break  // needs no download, see above
        }
      }
    }
  }
  private func fail(_ why: String) { timer?.invalidate(); failed = why }

  /// The file and its checksum from the release page. The checksum decides; the disk program counts it again.
  private func download(_ name: String, _ then: @escaping (Result<(URL, String), Error>) -> Void) {
    if let k = kept, k.name == name, FileManager.default.fileExists(atPath: k.file.path) { part = 0.3; return then(.success((k.file, k.sha))) }
    forget()
    step = "Downloading Fortuan OS"
    // the newest release that has it: not every update of the app brings a new Fortuan OS
    session.dataTask(with: URL(string: Work.releases)!) { d, _, e in
      let all = (d.flatMap { try? JSONSerialization.jsonObject(with: $0) }) as? [[String: Any]] ?? []
      for one in all where one["draft"] as? Bool == false && one["prerelease"] as? Bool == false {
        func link(_ name: String) -> URL? {
          (one["assets"] as? [[String: Any]])?.first { $0["name"] as? String == name }.flatMap { $0["browser_download_url"] as? String }.flatMap(URL.init(string:)).flatMap { $0.scheme == "https" && $0.host == "github.com" ? $0 : nil }
        }
        if let file = link(name), let sums = link(name + ".sha256") { return self.fetch(name, file, sums, then) }
      }
      DispatchQueue.main.async { then(.failure(e ?? URLError(.fileDoesNotExist))) }
    }.resume()
  }
  private func fetch(_ name: String, _ file: URL, _ sums: URL, _ then: @escaping (Result<(URL, String), Error>) -> Void) {
    session.dataTask(with: sums) { d, r, e in
      let sha = d.flatMap { String(data: $0, encoding: .utf8) }?.split(whereSeparator: { $0.isWhitespace }).first.map { $0.lowercased() } ?? ""
      guard (r as? HTTPURLResponse)?.statusCode == 200, sha.count == 64, sha.allSatisfy({ $0.isHexDigit }) else {
        DispatchQueue.main.async { then(.failure(e ?? URLError(.fileDoesNotExist))) }; return
      }
      self.got = { r in DispatchQueue.main.async { if case .success(let f) = r { self.kept = (name, f, sha) }; then(r.map { ($0, sha) }) } }
      self.session.downloadTask(with: file).resume()
    }.resume()
  }
  func urlSession(_ s: URLSession, downloadTask t: URLSessionDownloadTask, didWriteData: Int64, totalBytesWritten n: Int64, totalBytesExpectedToWrite all: Int64) {
    guard all > 0 else { return }
    DispatchQueue.main.async { self.part = 0.3 * Double(n) / Double(all) }
  }
  func urlSession(_ s: URLSession, downloadTask t: URLSessionDownloadTask, didFinishDownloadingTo at: URL) {
    guard (t.response as? HTTPURLResponse)?.statusCode == 200 else { got?(.failure(URLError(.badServerResponse))); got = nil; return }
    let to = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    got?(Result { try FileManager.default.moveItem(at: at, to: to); return to }); got = nil
  }
  func urlSession(_ s: URLSession, task: URLSessionTask, didCompleteWithError e: Error?) { if let e = e { got?(.failure(e)); got = nil } }

  /// macOS asks for the password; then fortuan-os-disk works on its own and tells how far it is in status.txt.
  private func run(_ args: [String]) {
    // it runs as administrator: only from a place that nobody but root can change
    let tool = Work.disk, own = [tool, (tool as NSString).deletingLastPathComponent].allSatisfy {
      var st = stat(); return lstat($0, &st) == 0 && st.st_uid == 0 && st.st_mode & 0o022 == 0 && st.st_mode & S_IFMT != S_IFLNK
    }
    guard own else { return fail("The app is not complete. Install it again.") }
    // macOS asks for the permission to use outside disks in the name of the window, not of the program behind it
    if args[0] == "write" { let f = open("/dev/" + args[1], O_RDWR); if f >= 0 { close(f) } }
    let from = part, status = "/Library/Application Support/Fortuan OS/status.txt", began = Date()
    step = "Waiting for your password"
    timer = Timer.scheduledTimer(withTimeInterval: 0.3, repeats: true) { [weak self] _ in
      guard let changed = (try? FileManager.default.attributesOfItem(atPath: status))?[.modificationDate] as? Date, changed > began,
            let line = (try? String(contentsOfFile: status, encoding: .utf8))?.split(separator: "\n").last, let cut = line.firstIndex(of: " "), let n = Double(line[..<cut]) else { return }
      let words = line[line.index(after: cut)...]
      if words == "DONE" || words.hasPrefix("NO:") { return }  // the program's own end says that
      self?.step = String(words); self?.part = from + (1 - from) * n / 100
    }
    // each argument goes through AppleScript's own quoting for the shell
    let quoted = ([tool] + args).map { "quoted form of \"" + $0.replacingOccurrences(of: "\\", with: "\\\\").replacingOccurrences(of: "\"", with: "\\\"") + "\"" }
    let script = "do shell script " + quoted.joined(separator: " & \" \" & ") + " with prompt \"Fortuan OS is about to change the disk you chose.\" with administrator privileges"
    let p = Process(), err = Pipe()
    p.executableURL = URL(fileURLWithPath: "/usr/bin/osascript"); p.arguments = ["-e", script]
    p.standardOutput = FileHandle.nullDevice; p.standardError = err
    DispatchQueue.global().async {
      var words = "", code: Int32 = -1
      if (try? p.run()) != nil { words = String(data: err.fileHandleForReading.readDataToEndOfFile(), encoding: .utf8) ?? ""; p.waitUntilExit(); code = p.terminationStatus }
      DispatchQueue.main.async {
        self.timer?.invalidate()
        if code == 0 { self.part = 1; self.page = .done; self.forget() }
        else if words.trimmingCharacters(in: .whitespacesAndNewlines).hasSuffix("(-128)") { self.page = .ready }  // Cancel in the password window
        else { self.forget(); self.fail(Work.plain(words)) }
      }
    }
  }
  func forget() { if let k = kept { try? FileManager.default.removeItem(at: k.file) }; kept = nil }
  /// "0:97: execution error: The disk has changed. (1)" -> "The disk has changed."
  static func plain(_ s: String) -> String {
    var t = s.trimmingCharacters(in: .whitespacesAndNewlines)
    if let r = t.range(of: "execution error: ") { t = String(t[r.upperBound...]) }
    if let r = t.range(of: "NO: ", options: .backwards) { t = String(t[r.upperBound...]) }  // before it: every step on the way
    if let r = t.range(of: #"\s*\(-?\d+\)$"#, options: .regularExpression) { t.removeSubrange(r) }
    return t.isEmpty ? "It stopped without a word. Look at the disk in Disk Utility." : t
  }
}
