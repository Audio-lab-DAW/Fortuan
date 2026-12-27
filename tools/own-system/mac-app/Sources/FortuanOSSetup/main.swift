// The window of "Fortuan OS": where it goes, the checks, how much room, and the work. Each page shows everything it has.
import AppKit
import DiskPlan
import SwiftUI

let accent = Color(red: 0x2f / 255, green: 0x6f / 255, blue: 0xe6 / 255)
func grey(_ h: Int) -> Color { Color(red: Double(h >> 16 & 255) / 255, green: Double(h >> 8 & 255) / 255, blue: Double(h & 255) / 255) }

struct Push: ButtonStyle {
  var main = false
  @Environment(\.isEnabled) private var on
  func makeBody(configuration c: Configuration) -> some View {
    c.label.font(.system(size: 13, weight: .medium)).foregroundColor(main ? .white : grey(0xe4e4e6))
      .padding(.horizontal, 16).frame(minWidth: 84, minHeight: 28)
      .background(RoundedRectangle(cornerRadius: 6).fill(main ? accent : grey(0x2a2b2d)))
      .overlay(RoundedRectangle(cornerRadius: 6).stroke(grey(0x424345), lineWidth: main ? 0 : 1))
      .opacity(on ? (c.isPressed ? 0.75 : 1) : 0.4)
  }
}

extension Place { var row: String { kind.rawValue + target } }
struct Row: View {
  let place: Place, on: Bool, tap: () -> Void
  var icon: String { [.beside: "laptopcomputer", .part: "square.split.2x1", .disk: "externaldrive.fill", .stick: "mediastick", .remove: "trash.fill"][place.kind]! }
  var tint: Color { [.beside: Color(red: 0.18, green: 0.48, blue: 1), .part: Color(red: 0.6, green: 0.36, blue: 0.96), .disk: Color(red: 0.95, green: 0.6, blue: 0.2), .stick: Color(red: 0.25, green: 0.75, blue: 0.5), .remove: Color(red: 0.9, green: 0.3, blue: 0.3)][place.kind]! }
  var body: some View {
    Button(action: tap) {
      HStack(spacing: 12) {
        Image(systemName: icon).font(.system(size: 18)).foregroundColor(.white).frame(width: 36, height: 36).background(RoundedRectangle(cornerRadius: 8).fill(tint))
        VStack(alignment: .leading, spacing: 2) {
          Text(place.name).font(.system(size: 13, weight: .semibold)).foregroundColor(grey(0xe4e4e6)).lineLimit(1)
          Text(place.no.map { $0.contains(backWords) ? "Not free now. See below." : $0 } ?? place.note).font(.system(size: 12)).foregroundColor(grey(0xacacae)).fixedSize(horizontal: false, vertical: true)
        }
        Spacer(minLength: 0)
        if on { Image(systemName: "checkmark.circle.fill").foregroundColor(accent).font(.system(size: 17)) }
      }
      .padding(10).frame(maxWidth: .infinity, alignment: .leading)
      .background(RoundedRectangle(cornerRadius: 9).fill(on ? accent.opacity(0.16) : grey(0x242627)))
      .overlay(RoundedRectangle(cornerRadius: 9).stroke(on ? accent : grey(0x2e2f30)))
      .contentShape(Rectangle())
    }
    .buttonStyle(.plain).disabled(place.no != nil).opacity(place.no == nil ? 1 : 0.75)
    .accessibilityLabel("\(place.name). \(place.no ?? place.note)").accessibilityAddTraits(on ? .isSelected : [])
  }
}

struct Window: View {
  @ObservedObject var w: Work
  static let names: [Page: String] = [.welcome: "Welcome", .checks: "Checks", .place: "Where", .room: "Room", .ready: "Ready", .work: "Install", .done: "Start"]

  var body: some View {
    HStack(spacing: 0) {
      VStack(alignment: .leading, spacing: 0) {
        Image(nsImage: NSApp.applicationIconImage).resizable().frame(width: 64, height: 64).padding(.bottom, 18)
        ForEach(w.pages, id: \.rawValue) { p in
          Text(Window.names[p]!).font(.system(size: 13, weight: p == w.page ? .semibold : .regular))
            .foregroundColor(p == w.page ? grey(0xe4e4e6) : grey(0x838485)).padding(.vertical, 5)
        }
        Spacer()
      }
      .padding(22).frame(width: 150, alignment: .leading).frame(maxHeight: .infinity).background(grey(0x171819))
      VStack(alignment: .leading, spacing: 0) {
        ScrollView { page.frame(maxWidth: .infinity, alignment: .leading).padding(26) }
        Rectangle().fill(grey(0x2e2f30)).frame(height: 1)
        HStack(spacing: 10) { Spacer(); foot }.padding(16)
      }
      .background(grey(0x1f2021))
    }
    .frame(width: 720, height: 480).preferredColorScheme(.dark)
  }

  func title(_ s: String) -> some View { Text(s).font(.system(size: 22, weight: .bold)).foregroundColor(grey(0xe4e4e6)).padding(.bottom, 10) }
  func words(_ s: String) -> some View { Text(s).font(.system(size: 13)).foregroundColor(grey(0xacacae)).fixedSize(horizontal: false, vertical: true).textSelection(.enabled).padding(.bottom, 8) }
  func line(_ s: String, _ fine: Bool) -> some View {
    HStack(alignment: .firstTextBaseline, spacing: 9) {
      Image(systemName: fine ? "checkmark.circle.fill" : "exclamationmark.triangle.fill").foregroundColor(fine ? .green : .orange)
      Text(s).font(.system(size: 13)).foregroundColor(grey(0xe4e4e6)).fixedSize(horizontal: false, vertical: true)
    }.padding(.vertical, 4)
  }

  @ViewBuilder var page: some View {
    switch w.page {
    case .welcome:
      VStack(alignment: .leading, spacing: 0) {
        title("Fortuan OS")
        words("The MacBook starts straight into Fortuan. macOS and everything in it stay, and you can start either one.")
        words("It goes beside macOS, onto an outside disk, or onto a USB stick.")
        words("Nothing changes until you press Install on the last page.")
      }
    case .checks:
      VStack(alignment: .leading, spacing: 0) {
        title("Checks")
        if w.checks.isEmpty { words("Looking at this Mac…") }
        ForEach(w.checks) { line($0.text, $0.fine) }
        Toggle("I have a backup of this Mac", isOn: $w.backup).font(.system(size: 13)).padding(.top, 14).padding(.bottom, 6)
        words("Fortuan OS only takes the room you give it. A backup covers what nobody thought of.")
      }
    case .place:
      VStack(alignment: .leading, spacing: 8) {
        title("Where should Fortuan OS go?")
        ForEach(w.places, id: \.row) { p in Row(place: p, on: w.chosen == p) { w.choose(p) } }
        ForEach(w.places.compactMap { $0.no }.filter { $0.contains(backWords) }, id: \.self) { words($0) }  // to be copied, not typed
        if !w.places.contains(where: { $0.kind == .stick || $0.kind == .disk }) { words("Plug in a USB stick or an outside disk to see it here.") }
      }
    case .room:
      VStack(alignment: .leading, spacing: 0) {
        title("How much room?")
        GeometryReader { g in
          let used = max(0, w.macSize - w.macFree), all = max(1, w.macSize)
          HStack(spacing: 2) {
            block("macOS and files", used, grey(0x424345), g.size.width * used / all)
            block("Free", max(0, w.macFree - w.size), grey(0x2a2b2d), g.size.width * max(0, w.macFree - w.size) / all)
            block("Fortuan", w.size, accent, g.size.width * w.size / all)
          }
        }.frame(height: 64).padding(.vertical, 12)
        Slider(value: Binding(get: { w.size }, set: { w.size = $0.rounded(.down) }), in: Double(leastRoom / gigabyte)...max(Double(leastRoom / gigabyte) + 1, w.most)).accessibilityLabel("Room for Fortuan OS in GB")
        words("\(Int(w.size)) GB for Fortuan OS, your songs and samples." + (w.size >= 32 ? " 8 GB of it is a shared folder that macOS opens too." : "")).padding(.top, 8)
      }
    case .ready:
      VStack(alignment: .leading, spacing: 0) {
        title(w.wipes ? "Erase \(w.chosen?.name ?? "")?" : w.removes ? "\(w.chosen?.loses.isEmpty == false ? "Remove Fortuan OS" : "Give the room back")?" : "Ready")
        if w.removes {
          if let l = w.chosen?.loses, !l.isEmpty { words("This is deleted: \(l.joined(separator: ", ")). Copy what you want to keep first.") }
          line("Stays as it is: macOS and your files in it", true)
          Toggle(w.chosen?.loses.isEmpty == false ? "Remove Fortuan OS and everything in it" : "Give the room to macOS", isOn: $w.erase).font(.system(size: 13)).padding(.vertical, 8)
          words("This can take some minutes. Keep the charger in.")
        } else
        if w.wipes {
          words("Everything on it is deleted" + ((w.chosen?.loses.isEmpty ?? true) ? "." : ": \(w.chosen!.loses.joined(separator: ", ")).") + " This Mac's own disk is not touched.")
          Toggle("Erase \(w.chosen?.name ?? ""), \(w.chosen?.note.components(separatedBy: ", ").dropFirst().first ?? "")", isOn: $w.erase).font(.system(size: 13))
        } else {
          line(w.chosen?.kind == .beside ? "New: \(Int(w.size)) GB for Fortuan beside macOS" : w.chosen?.name == "Room for Fortuan" ? "Fortuan OS goes into the room made before" : "Fortuan OS goes into the part FORTUAN", true)
          if w.chosen?.note.hasPrefix("Not finished") ?? false { line("Its unfinished parts are erased. If there is a file in one, nothing is changed", true) }
          if w.chosen?.kind == .part && w.chosen?.name != "Room for Fortuan" { line("The part FORTUAN is erased and divided. If there is a file in it, nothing is changed", true) }
          line("Stays as it is: macOS, your files, every other part", true)
          words("This can take some minutes. Keep the charger in.").padding(.top, 8)
        }
      }
    case .work:
      VStack(alignment: .leading, spacing: 0) {
        title(w.failed != nil ? "It stopped" : w.removes ? "Removing" : "Installing")
        if let f = w.failed { words(f) } else {
          ProgressView(value: min(1, w.part)).tint(accent)
          words(w.step).padding(.top, 8)
          words(w.removes ? "Keep the charger in." : "Do not unplug anything.")
        }
      }
    case .done:
      VStack(alignment: .leading, spacing: 0) {
        if w.wipes {
          title("\(w.chosen?.kind == .stick ? "The stick" : "The disk") is ready")
          words("Plug it into the MacBook, restart and hold Option until you see the disks. Choose Fortuan.")
          words("Without it, the MacBook starts macOS as always.")
        } else if w.removes {
          title("Done")
          words("macOS has the room again.")
          words("If the Mac starts slowly now, choose macOS in System Settings, Startup Disk.")
        } else {
          title("Restart the MacBook")
          words("Hold Option until you see the disks. Choose EFI Boot. Fortuan OS finishes by itself.")
          words("macOS starts as always when you choose Macintosh HD.")
        }
      }
    }
  }
  func block(_ s: String, _ n: Double, _ c: Color, _ width: CGFloat) -> some View {
    VStack(spacing: 2) { Text(s); Text("\(Int(n)) GB") }.font(.system(size: 11)).foregroundColor(.white).lineLimit(1).minimumScaleFactor(0.7)
      .frame(width: max(0, width - 2)).frame(maxHeight: .infinity).background(RoundedRectangle(cornerRadius: 5).fill(c)).clipped()
  }

  @ViewBuilder var foot: some View {
    switch w.page {
    case .work: if w.failed != nil { Button("Choose Again") { w.failed = nil; w.erase = false; w.page = .place; w.look() }.buttonStyle(Push(main: true)) }
    case .done:
      Button("Quit") { NSApp.terminate(nil) }.buttonStyle(Push())
    default:
      if w.page == .checks || w.page == .place { Button("Look Again") { w.look() }.buttonStyle(Push()).disabled(w.reading) }
      if w.page != .welcome { Button("Back") { w.move(-1) }.buttonStyle(Push()) }
      if w.page == .ready { Button(w.removes ? "Remove" : "Install") { w.start() }.buttonStyle(Push(main: true)).disabled(!w.canGo) }
      else { Button("Continue") { w.move(1) }.buttonStyle(Push(main: true)).disabled(!w.canGo).keyboardShortcut(.defaultAction) }
    }
  }
}

final class Delegate: NSObject, NSApplicationDelegate, NSWindowDelegate {
  let work = Work()
  var window: NSWindow!
  func applicationDidFinishLaunching(_ n: Notification) {
    window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 720, height: 480), styleMask: [.titled, .closable, .miniaturizable], backing: .buffered, defer: false)
    window.isReleasedWhenClosed = false; window.delegate = self
    window.title = "Fortuan OS"; window.appearance = NSAppearance(named: .darkAqua)
    window.contentView = NSHostingView(rootView: Window(w: work)); window.center(); window.makeKeyAndOrderFront(nil)
    NSApp.activate(ignoringOtherApps: true)
    #if TRIAL
    if let to = ProcessInfo.processInfo.environment["SHOTS"] { return shots(to) }
    #endif
    work.look()
  }
  #if TRIAL
  /// A picture of every page with made-up disks, to look at where no screen is.
  func shots(_ folder: String) {
    var left: [(String, () -> Void)] = Work.trialPages(work)
    func next() {
      guard !left.isEmpty else { exit(0) }
      let (name, set) = left.removeFirst(); set()
      DispatchQueue.main.asyncAfter(deadline: .now() + 0.7) {
        let v = self.window.contentView!, rep = v.bitmapImageRepForCachingDisplay(in: v.bounds)!
        v.cacheDisplay(in: v.bounds, to: rep)
        try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: folder + "/" + name + ".png"))
        next()
      }
    }
    next()
  }
  #endif
  /// The work goes on without the window; it stays, so that nobody thinks it was cancelled.
  func windowShouldClose(_ w: NSWindow) -> Bool { !(work.page == .work && work.failed == nil) }
  func applicationShouldTerminateAfterLastWindowClosed(_ a: NSApplication) -> Bool { true }
  func applicationShouldTerminate(_ a: NSApplication) -> NSApplication.TerminateReply {
    // the disk program would go on to its end anyway; closing now would only hide how far it is
    if work.page == .work && work.failed == nil { return .terminateCancel }
    work.forget()
    return .terminateNow
  }
}

let app = NSApplication.shared, delegate = Delegate()
let menu = NSMenu(), item = NSMenuItem(), sub = NSMenu()
sub.addItem(withTitle: "Quit Fortuan OS", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
item.submenu = sub; menu.addItem(item); app.mainMenu = menu
app.setActivationPolicy(.regular); app.delegate = delegate; app.run()
