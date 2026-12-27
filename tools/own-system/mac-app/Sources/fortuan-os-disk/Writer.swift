// Writes Fortuan-OS-MacBook.img.xz onto a whole outside disk or stick.
//
// The order keeps a half-written stick from ever looking finished: the old list of parts is wiped first, the image follows
// from its second megabyte on, all of it is read back, and only then the first megabyte (the new list of parts) is written.
import Compression
import CryptoKit
import DiskPlan
import Foundation

let piece = 1 << 20

func hex(_ d: SHA256.Digest) -> String { d.map { String(format: "%02x", $0) }.joined() }

/// Unpacks an .xz file piece by piece. The checksum of the packed file is counted on the way.
final class Unpacker {
  private let file: FileHandle
  private var stream = UnsafeMutablePointer<compression_stream>.allocate(capacity: 1)
  private let input = UnsafeMutablePointer<UInt8>.allocate(capacity: piece)
  private var over = false, ended = false
  private(set) var packed = SHA256()

  init(_ url: URL) throws {
    file = try FileHandle(forReadingFrom: url)
    guard compression_stream_init(stream, COMPRESSION_STREAM_DECODE, COMPRESSION_LZMA) == COMPRESSION_STATUS_OK else { throw Reason(stringLiteral: "The image cannot be unpacked.") }
    stream.pointee.src_ptr = UnsafePointer(input); stream.pointee.src_size = 0
  }
  deinit { compression_stream_destroy(stream); stream.deallocate(); input.deallocate(); try? file.close() }

  /// Up to `piece` bytes; less only at the end, 0 after it.
  func next(_ out: UnsafeMutablePointer<UInt8>) throws -> Int {
    stream.pointee.dst_ptr = out; stream.pointee.dst_size = piece
    while stream.pointee.dst_size > 0 && !ended {
      if stream.pointee.src_size == 0 && !over {
        try autoreleasepool {
          let d = try file.read(upToCount: piece) ?? Data()
          packed.update(data: d); over = d.isEmpty
          d.copyBytes(to: input, count: d.count)
          stream.pointee.src_ptr = UnsafePointer(input); stream.pointee.src_size = d.count
        }
      }
      let before = stream.pointee.dst_size, left = stream.pointee.src_size
      switch compression_stream_process(stream, over ? Int32(COMPRESSION_STREAM_FINALIZE.rawValue) : 0) {
      case COMPRESSION_STATUS_END: ended = true
      case COMPRESSION_STATUS_OK: if over && stream.pointee.dst_size == before && stream.pointee.src_size == left { throw Reason(stringLiteral: "The image is cut off.") }
      default: throw Reason(stringLiteral: "The image is damaged.")
      }
    }
    return piece - stream.pointee.dst_size
  }
  /// The packed file's checksum, with whatever is left of it read too.
  func finish() throws -> String {
    while try autoreleasepool(invoking: { () -> Bool in guard let d = try file.read(upToCount: piece), !d.isEmpty else { return false }; packed.update(data: d); return true }) {}
    return hex(packed.finalize())
  }
}

func checksum(of url: URL) throws -> String {
  let f = try FileHandle(forReadingFrom: url); defer { try? f.close() }
  var h = SHA256()
  while true {
    let more = try autoreleasepool { () -> Bool in guard let d = try f.read(upToCount: piece), !d.isEmpty else { return false }; h.update(data: d); return true }
    if !more { return hex(h.finalize()) }
  }
}

struct InUse: Error { let code: Int32 }

/// The raw disk, held so that nobody else can open it for writing.
final class RawDisk {
  let fd: Int32
  init(_ id: String) throws {
    fd = open("/dev/r" + id, O_RDWR | O_EXLOCK | O_NONBLOCK | O_NOFOLLOW)
    if fd < 0 {
      let e = errno
      if e == EPERM || e == EACCES { throw Reason(stringLiteral: "macOS does not let Fortuan OS use this disk. Allow it in System Settings, Privacy & Security, Files and Folders. Nothing was changed.") }
      throw InUse(code: e)
    }
    var st = stat()
    guard fstat(fd, &st) == 0, st.st_mode & S_IFMT == S_IFCHR else { throw Reason(stringLiteral: "This is not a disk.") }
  }
  deinit { close(fd) }
  /// Blocks of 512 bytes; the image's list of parts is made for those.
  func blocks() throws -> (count: Int64, bytes: Int64) {
    // <sys/disk.h>: DKIOCGETBLOCKSIZE = _IOR('d', 24, uint32_t), DKIOCGETBLOCKCOUNT = _IOR('d', 25, uint64_t)
    var block: UInt32 = 0, count: UInt64 = 0
    guard ioctl(fd, 0x4004_6418, &block) == 0, ioctl(fd, 0x4008_6419, &count) == 0 else { throw Reason(stringLiteral: "The disk does not tell its size.") }
    return (Int64(count), Int64(block))
  }
  func write(_ p: UnsafeRawPointer, _ n: Int, at: Int64) throws {
    var done = 0
    while done < n {
      let w = pwrite(fd, p + done, n - done, at + Int64(done))
      if w < 0 && errno == EINTR { continue }
      guard w > 0 else { throw Reason(stringLiteral: "Writing stopped: \(String(cString: strerror(errno))). Was it unplugged?") }
      done += w
    }
  }
  func read(_ p: UnsafeMutableRawPointer, _ n: Int, at: Int64) throws {
    var done = 0
    while done < n {
      let r = pread(fd, p + done, n - done, at + Int64(done))
      if r < 0 && errno == EINTR { continue }
      guard r > 0 else { throw Reason(stringLiteral: "Reading back stopped: \(r == 0 ? "the disk ended" : String(cString: strerror(errno))).") }
      done += r
    }
  }
  func flush() throws {
    // DKIOCSYNCHRONIZECACHE = _IO('d', 22): out of the stick's own memory too
    guard fsync(fd) == 0 || errno == ENOTSUP || errno == EINVAL else { throw Reason(stringLiteral: "The disk did not keep what was written (\(errno)).") }
    if ioctl(fd, 0x2000_6416) != 0 && errno != ENOTTY && errno != ENOTSUP { throw Reason(stringLiteral: "The disk did not keep what was written (\(errno)).") }
  }
}

/// `check` runs last before the disk is opened: is it still all as the person saw it? Opening it for writing makes macOS forget
/// its parts, so from then on `same` asks only for the number the kernel gave it when it was plugged in.
/// `unmount` comes after everything that can be wrong with the download, so such a mistake leaves the disk alone.
/// `free` erases the list of parts with diskutil, for a disk that macOS holds on to although nothing on it is in use.
func writeImage(_ image: URL, sha: String, to id: String, size: Int64, check: () throws -> Void, unmount: () -> Bool, same: () -> Bool, free: () -> Bool, say: (String, Double) -> Void) throws {
  say("Checking the download", 0)
  guard try checksum(of: image) == sha else { throw Reason(stringLiteral: "The download is damaged. Nothing was changed.") }

  // Unpacked once without writing: the image is whole and fits, before anything on the disk is touched.
  let buf = UnsafeMutablePointer<UInt8>.allocate(capacity: piece); defer { buf.deallocate() }
  var total: Int64 = 0
  let dry = try Unpacker(image)
  do { while case let n = try dry.next(buf), n > 0 { total += Int64(n) } } catch let r as Reason { throw Reason(stringLiteral: r.text + " Nothing was changed.") }
  guard try dry.finish() == sha else { throw Reason(stringLiteral: "The download has changed. Nothing was changed.") }
  guard total > Int64(4 * piece), total % 512 == 0 else { throw Reason(stringLiteral: "This is not an image of Fortuan OS. Nothing was changed.") }
  guard total <= size else { throw Reason(stringLiteral: "Fortuan OS does not fit: \(gb(total)) needed. Nothing was changed.") }

  try check()
  guard unmount() else { throw Reason(stringLiteral: "Something on this disk is open. Close it and try again. Nothing was changed.") }
  var held: RawDisk?, untouched = " Nothing was changed."
  do { held = try RawDisk(id) } catch is InUse {
    // Not in use by anyone (it was unmounted), but macOS keeps hold of a Mac format for a while. Its list of parts goes, then again;
    // diskutil can fail at that and still have done it, so what counts is whether the disk opens.
    untouched = " Its old files may be gone."
    for turn in 0..<6 where held == nil {
      if turn > 0 { sleep(UInt32(turn)) }
      guard same() else { throw Reason(stringLiteral: "The disk was unplugged, or it is another one now." + (turn == 0 ? " Nothing was changed." : untouched)) }
      let gone = free()
      #if TRIAL
      print("free, turn \(turn): \(gone)")
      #endif
      _ = unmount()
      held = try? RawDisk(id)
    }
  }
  guard let disk = held else { throw Reason(stringLiteral: "macOS does not let go of this disk." + untouched + " Plug it in again and start over.") }
  let (count, block) = try disk.blocks()
  guard same(), count * block == size else { throw Reason(stringLiteral: "This is another disk now." + untouched) }
  guard block == 512 else { throw Reason(stringLiteral: "The MacBook cannot start from this disk (blocks of \(block) bytes)." + untouched) }
  do { try disk.flush() } catch { throw Reason(stringLiteral: "This disk does not confirm what is written to it. Take another one." + untouched) }

  // the raw disk wants whole blocks, 4096 at most
  func whole(_ n: Int) -> Int { (n + 4095) / 4096 * 4096 }
  let zero = UnsafeMutableRawPointer.allocate(byteCount: piece, alignment: 4096); defer { zero.deallocate() }
  memset(zero, 0, piece)
  say("Erasing", 0.02)
  try disk.write(zero, piece, at: 0)
  try disk.write(zero, piece, at: size - Int64(piece))
  try disk.flush()

  let first = UnsafeMutablePointer<UInt8>.allocate(capacity: piece); defer { first.deallocate() }
  var at: Int64 = 0, wrote = SHA256()
  let xz = try Unpacker(image)
  while true {
    let n = try xz.next(at == 0 ? first : buf)
    if n == 0 { break }
    let p = at == 0 ? first : buf
    memset(p + n, 0, piece - n)
    wrote.update(bufferPointer: UnsafeRawBufferPointer(start: p, count: n))
    // the last piece may be short: whole blocks, but never past the end of the disk
    if at > 0 { try disk.write(p, min(whole(n), Int(size - at)), at: at) }
    at += Int64(n)
    #if TRIAL
    if ProcessInfo.processInfo.environment["TRIAL_SLOW"] != nil { usleep(30_000) }  // time to pull it
    #endif
    say("Writing Fortuan OS", 0.03 + 0.6 * Double(at) / Double(total))
  }
  guard at == total, try xz.finish() == sha else { throw Reason(stringLiteral: "The download changed while it was written. Start again.") }
  try disk.flush()

  var seen = SHA256()
  seen.update(bufferPointer: UnsafeRawBufferPointer(start: first, count: piece))
  at = Int64(piece)
  while at < total {
    let n = Int(min(Int64(piece), total - at))
    try disk.read(buf, min(whole(n), Int(size - at)), at: at)
    seen.update(bufferPointer: UnsafeRawBufferPointer(start: buf, count: n))
    at += Int64(n)
    say("Reading it back", 0.63 + 0.36 * Double(at) / Double(total))
  }
  guard seen.finalize() == wrote.finalize() else { throw Reason(stringLiteral: "The stick gave back something else than was written. It is probably worn out. Take another one.") }

  try disk.write(first, piece, at: 0)
  try disk.flush()
  try disk.read(buf, piece, at: 0)
  guard memcmp(first, buf, piece) == 0 else {
    try? disk.write(zero, piece, at: 0)
    throw Reason(stringLiteral: "The stick did not keep its start. Take another one.")
  }
}
