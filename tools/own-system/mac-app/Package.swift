// swift-tools-version:5.7
// "Fortuan OS for this MacBook": the Mac app that finds or makes a place for Fortuan OS. README.md has the rules.
import PackageDescription

var targets: [Target] = [
  .target(name: "DiskPlan"),  // what may be touched and what not: no writing, tested with made-up disks on any system
  .testTarget(name: "DiskPlanTests", dependencies: ["DiskPlan"]),
]
#if os(macOS)
targets.append(.executableTarget(name: "fortuan-os-disk", dependencies: ["DiskPlan"]))  // the only part that writes
targets.append(.executableTarget(name: "FortuanOSSetup", dependencies: ["DiskPlan"]))   // the window; changes nothing by itself
#endif
let package = Package(name: "FortuanOSSetup", platforms: [.macOS(.v12)], targets: targets)
