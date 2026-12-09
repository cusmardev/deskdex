// DeskDex in the Mac menu bar.
//  - orb icon + "caught / total"; click = the compact dex (relay page, 127.0.0.1:8766);
//  - on every catch on the board: a small card drops down under the icon (animated creature, name,
//    "New!"), the creature is filed into the dex, the counter goes up, the card closes;
//  - the ball (PNG from the pack) leaves the board, crosses the screen and lands on the icon;
//  - the icon disappears when the DeskDex relay isn't running (relay stopped).
// Nothing leaves the Mac: we only talk to the local relay.
import AppKit
import WebKit

let BASE = "http://127.0.0.1:8766"
func jlog(_ m: String) {  // debug log: ~/Library/Logs/Dex.log
  let u = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Logs/Dex.log")
  let line = "\(Date()) \(m)\n"
  if let h = try? FileHandle(forWritingTo: u) { h.seekToEndOfFile(); h.write(line.data(using: .utf8)!); try? h.close() }
  else { try? line.write(to: u, atomically: true, encoding: .utf8) }
}

struct LastCatch: Decodable { let id: Int; let name: String; let shiny: Bool; let isNew: Bool; let rarity: String?; let at: Double; let image: String? }
struct Orb: Decodable { let image: String; let w: Int; let h: Int; let n: Int }
struct Delay: Decodable { let min: Double; let max: Double }
struct Status: Decodable { let caught: Int; let total: Int; let board: Bool; let last: LastCatch?; let boardSide: String?; let orb: Orb?; let delay: Delay? }

// window that macOS doesn't snap back onto the main screen
final class FreePanel: NSPanel {
  override func constrainFrameRect(_ r: NSRect, to s: NSScreen?) -> NSRect { r }
}

final class App: NSObject, NSApplicationDelegate, WKNavigationDelegate {
  let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
  let popover = NSPopover()
  var web: WKWebView!
  var shownCount = -1
  var lastAt: Double = UserDefaults.standard.double(forKey: "lastSeenAt")
  var first = true
  var drop: NSPanel?
  var orbFrames: [CGImage] = []   // ball images (sprite sheet from the pack)
  var orbSrc = ""
  var side = "left"               // which side of the Mac the board is on
  var flight: NSPanel?
  var dropScreen: NSScreen?
  var delay = Delay(min: 10, max: 30)

  func applicationDidFinishLaunching(_ n: Notification) {
    item.isVisible = false
    if let b = item.button {
      b.image = App.orbIcon()
      b.imagePosition = .imageLeft
      b.font = NSFont.monospacedDigitSystemFont(ofSize: 12, weight: .medium)
      b.target = self
      b.action = #selector(toggle)
      b.sendAction(on: [.leftMouseUp, .rightMouseUp])
    }
    NSApp.appearance = NSAppearance(named: .darkAqua)   // dark everywhere
    makeWeb()
    popover.appearance = NSAppearance(named: .darkAqua)
    popover.contentSize = NSSize(width: 360, height: 580)
    popover.behavior = .transient
    // replay the last catch (testing): sh dex-mac/replay.sh
    DistributedNotificationCenter.default().addObserver(forName: NSNotification.Name("local.deskdex.dex.replay"), object: nil, queue: .main) { [weak self] _ in self?.replay() }
    poll()
    Timer.scheduledTimer(withTimeInterval: 1.0, repeats: true) { [weak self] _ in self?.poll() }
  }

  // small hand-drawn orb (no file to bundle): the DeskDex orb, turquoise with a diagonal gold band
  static func orbIcon() -> NSImage {
    let img = NSImage(size: NSSize(width: 16, height: 16), flipped: false) { r in
      let c = NSBezierPath(ovalIn: r.insetBy(dx: 1.5, dy: 1.5))
      NSColor(calibratedRed: 0.35, green: 0.77, blue: 0.89, alpha: 1).setFill(); c.fill()
      NSGraphicsContext.saveGraphicsState()
      c.addClip()
      // darker lower-right half for volume
      let shade = NSBezierPath(); shade.move(to: NSPoint(x: 16, y: 16)); shade.line(to: NSPoint(x: 16, y: 0)); shade.line(to: NSPoint(x: 0, y: 0)); shade.close()
      NSColor(calibratedRed: 0.20, green: 0.55, blue: 0.70, alpha: 1).setFill(); shade.fill()
      // diagonal gold band
      let band = NSBezierPath(); band.move(to: NSPoint(x: 0, y: 4)); band.line(to: NSPoint(x: 16, y: 12)); band.lineWidth = 2.6
      NSColor(calibratedRed: 1, green: 0.81, blue: 0.29, alpha: 1).setStroke(); band.stroke()
      NSGraphicsContext.restoreGraphicsState()
      NSColor(calibratedRed: 0.06, green: 0.13, blue: 0.20, alpha: 1).setStroke()
      c.lineWidth = 1.2; c.stroke()
      // highlight
      NSColor.white.setFill(); NSBezierPath(ovalIn: NSRect(x: 4.2, y: 9.6, width: 2.6, height: 2.2)).fill()
      return true
    }
    return img
  }

  // fresh web view on every open: after days of sleep, macOS can shut down the old one's
  // web engine and the popover stayed empty
  func makeWeb() {
    let cfg = WKWebViewConfiguration()
    let w = WKWebView(frame: NSRect(x: 0, y: 0, width: 360, height: 580), configuration: cfg)
    w.setValue(false, forKey: "drawsBackground")       // no white flash while loading
    w.underPageBackgroundColor = .black
    w.navigationDelegate = self
    web = w
    let vc = NSViewController()
    vc.view = w
    popover.contentViewController = vc
    popover.contentSize = NSSize(width: 360, height: 580)
  }

  // web engine died while the popover is open: rebuild and reload
  func webViewWebContentProcessDidTerminate(_ w: WKWebView) {
    guard w === web else { return }
    makeWeb()
    if popover.isShown { web.load(URLRequest(url: URL(string: BASE + "/?compact=1")!)) }
  }

  // "Open the full dex": in the browser, not in the popover
  func webView(_ w: WKWebView, decidePolicyFor a: WKNavigationAction, decisionHandler: @escaping (WKNavigationActionPolicy) -> Void) {
    if let u = a.request.url, u.query?.contains("settings=1") == true {
      decisionHandler(.cancel); popover.performClose(nil)
      DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { self.showMenu() }; return
    }
    if let u = a.request.url, u.query?.contains("open=1") == true {
      decisionHandler(.cancel); popover.performClose(nil)
      NSWorkspace.shared.open(URL(string: BASE + "/")!); return
    }
    decisionHandler(.allow)
  }

  @objc func toggle() {
    guard let b = item.button else { return }
    if let ev = NSApp.currentEvent, ev.type == .rightMouseUp || ev.modifierFlags.contains(.control) { showMenu(); return }
    if popover.isShown { popover.performClose(nil); return }
    makeWeb()
    web.load(URLRequest(url: URL(string: BASE + "/?compact=1")!))
    popover.show(relativeTo: b.bounds, of: b, preferredEdge: .minY)
    NSApp.activate(ignoringOtherApps: true)
  }

  // ---------------------------------------------------------------- settings (right-click on the icon)
  //  animation screen: a specific screen or the one with the mouse; side of the board relative to that screen
  var chosenScreen: String { UserDefaults.standard.string(forKey: "animScreen") ?? "" }   // "" = screen with the mouse
  func showMenu() {
    let m = NSMenu()
    let t = NSMenuItem(title: "Animation settings", action: nil, keyEquivalent: ""); t.isEnabled = false; m.addItem(t)
    let scr = NSMenuItem(title: "Animation screen", action: nil, keyEquivalent: "")
    let sub = NSMenu()
    let mouseItem = NSMenuItem(title: "The one with the mouse", action: #selector(pickScreen(_:)), keyEquivalent: "")
    mouseItem.representedObject = ""; mouseItem.target = self; mouseItem.state = chosenScreen.isEmpty ? .on : .off; sub.addItem(mouseItem)
    sub.addItem(.separator())
    for sc in NSScreen.screens {
      let it = NSMenuItem(title: sc.localizedName + (sc == NSScreen.screens.first ? " (main)" : ""), action: #selector(pickScreen(_:)), keyEquivalent: "")
      it.representedObject = sc.localizedName; it.target = self; it.state = chosenScreen == sc.localizedName ? .on : .off; sub.addItem(it)
    }
    scr.submenu = sub; m.addItem(scr)
    let cc = NSMenuItem(title: "The board is", action: nil, keyEquivalent: "")
    let sub2 = NSMenu()
    for (k, lbl) in [("left", "Left of this screen"), ("right", "Right of this screen")] {
      let it = NSMenuItem(title: lbl, action: #selector(pickSide(_:)), keyEquivalent: "")
      it.representedObject = k; it.target = self; it.state = side == k ? .on : .off; sub2.addItem(it)
    }
    cc.submenu = sub2; m.addItem(cc)
    let dd = NSMenuItem(title: "Delay between encounters", action: nil, keyEquivalent: "")
    let sub3 = NSMenu()
    for (a, b, lbl) in [(1.0, 3.0, "1 to 3 min (testing)"), (5, 15, "5 to 15 min"), (10, 30, "10 to 30 min (default)"), (20, 45, "20 to 45 min"), (30, 60, "30 min to 1 h"), (60, 120, "1 to 2 h")] {
      let it = NSMenuItem(title: lbl, action: #selector(pickDelay(_:)), keyEquivalent: "")
      it.representedObject = [a, b]; it.target = self; it.state = delay.min == a && delay.max == b ? .on : .off; sub3.addItem(it)
    }
    dd.submenu = sub3; m.addItem(dd)
    m.addItem(.separator())
    let rj = NSMenuItem(title: "Replay animation", action: #selector(replayMenu), keyEquivalent: ""); rj.target = self; m.addItem(rj)
    let gd = NSMenuItem(title: "Open the full dex", action: #selector(openBig), keyEquivalent: ""); gd.target = self; m.addItem(gd)
    item.menu = m
    item.button?.performClick(nil)   // shows the menu under the icon
    item.menu = nil
  }
  @objc func pickScreen(_ s: NSMenuItem) { UserDefaults.standard.set(s.representedObject as? String ?? "", forKey: "animScreen"); replayLater() }
  @objc func pickSide(_ s: NSMenuItem) {
    guard let c = s.representedObject as? String else { return }
    side = c
    var r = URLRequest(url: URL(string: BASE + "/api/side?s=" + c)!); r.httpMethod = "POST"
    URLSession.shared.dataTask(with: r).resume()
    replayLater()
  }
  func replayLater() { DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { self.replay() } }   // instant preview
  @objc func replayMenu() { replayLater() }
  @objc func pickDelay(_ s: NSMenuItem) {
    guard let v = s.representedObject as? [Double], v.count == 2 else { return }
    delay = Delay(min: v[0], max: v[1])
    var r = URLRequest(url: URL(string: BASE + "/api/delay?min=\(Int(v[0]))&max=\(Int(v[1]))")!); r.httpMethod = "POST"
    URLSession.shared.dataTask(with: r).resume()
  }

  @objc func openBig() { NSWorkspace.shared.open(URL(string: BASE + "/")!) }
  func animScreen() -> NSScreen? {
    if !chosenScreen.isEmpty, let sc = NSScreen.screens.first(where: { $0.localizedName == chosenScreen }) { return sc }
    let mouse = NSEvent.mouseLocation
    return NSScreen.screens.first { NSMouseInRect(mouse, $0.frame, false) }
  }

  func setCount(_ n: Int, _ total: Int) {
    shownCount = n
    item.button?.title = " \(n)/\(total)"
  }

  func poll() {
    var req = URLRequest(url: URL(string: BASE + "/api/status?short=1")!)
    req.timeoutInterval = 2
    URLSession.shared.dataTask(with: req) { [weak self] data, _, _ in
      DispatchQueue.main.async {
        guard let self = self else { return }
        guard let data = data, let e = try? JSONDecoder().decode(Status.self, from: data) else { self.item.isVisible = false; return }
        self.item.isVisible = true
        if let c = e.boardSide { self.side = c }
        if let dl = e.delay { self.delay = dl }
        if let o = e.orb, o.image != self.orbSrc { self.orbSrc = o.image; self.loadOrb(o) }
        if let d = e.last, d.at > self.lastAt {
          if self.first {  // at launch: don't replay an old catch
            self.remember(d.at)
          } else if Date().timeIntervalSince1970 * 1000 - d.at >= 1800 {  // give the orb time to leave the board
            self.remember(d.at)
            self.fly(d, total: e.total, after: e.caught)
            return
          } else { return }
        }
        self.first = false
        if self.drop == nil { self.setCount(e.caught, e.total) }
      }
    }.resume()
  }
  func loadOrb(_ o: Orb) {
    guard let path = o.image.addingPercentEncoding(withAllowedCharacters: .urlPathAllowed), let u = URL(string: BASE + path) else { return }
    URLSession.shared.dataTask(with: u) { [weak self] data, _, _ in
      guard let data = data, let rep = NSBitmapImageRep(data: data), let sheet = rep.cgImage else { return }
      let cols = max(1, sheet.width / o.w)
      var fr: [CGImage] = []
      for i in 0..<max(1, o.n) {
        let r = CGRect(x: (i % cols) * o.w, y: (i / cols) * o.h, width: o.w, height: o.h)
        if let c = sheet.cropping(to: r) { fr.append(App.trim(c)) }
      }
      DispatchQueue.main.async {
        guard let self = self, !fr.isEmpty else { return }
        self.orbFrames = [fr[0]]   // the sheet = 3 states (red, grey, empty): keep the red one
        self.item.button?.image = App.icon(from: fr[0])
      }
    }.resume()
  }
  // trims the transparent margin around the ball so it fills the icon
  static func trim(_ img: CGImage) -> CGImage {
    let w = img.width, h = img.height
    guard let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return img }
    ctx.draw(img, in: CGRect(x: 0, y: 0, width: w, height: h))
    guard let px = ctx.data?.assumingMemoryBound(to: UInt8.self) else { return img }
    var x0 = w, y0 = h, x1 = -1, y1 = -1
    for y in 0..<h { for x in 0..<w where px[(y * w + x) * 4 + 3] > 0 { x0 = min(x0, x); x1 = max(x1, x); y0 = min(y0, y); y1 = max(y1, y) } }
    if x1 < 0 { return img }
    let side = max(x1 - x0, y1 - y0) + 1
    let cx = (x0 + x1 + 1) / 2, cy = (y0 + y1 + 1) / 2
    let r = CGRect(x: cx - side / 2, y: cy - side / 2, width: side, height: side).intersection(CGRect(x: 0, y: 0, width: w, height: h))
    return img.cropping(to: r) ?? img
  }
  // 16x16 icon, same size as the drawn orb, crisp pixels
  static func icon(from c: CGImage) -> NSImage {
    NSImage(size: NSSize(width: 16, height: 16), flipped: false) { r in
      guard let g = NSGraphicsContext.current?.cgContext else { return false }
      g.interpolationQuality = .none
      let s = CGFloat(c.width) <= 14 ? CGFloat(c.width) : 16   // 14 px native = perfectly crisp
      g.draw(c, in: CGRect(x: (16 - s) / 2, y: (16 - s) / 2, width: s, height: s))
      return true
    }
  }

  // ---------------------------------------------------------------- the ball flying in from the board
  func fly(_ d: LastCatch, total: Int, after: Int) {
    jlog("fly \(d.name) frames=\(orbFrames.count) bw=\(item.button?.window?.frame ?? .zero) bwScreen=\(item.button?.window?.screen?.localizedName ?? "nil")")
    guard let bw = item.button?.window, let iconScreen = bw.screen ?? NSScreen.main, !orbFrames.isEmpty else {
      showDrop(d, total: total, after: after); return
    }
    flight?.close()
    // the screen you're working on (the one with the mouse); the icon sits at the same spot in its menu bar
    let screen = animScreen() ?? iconScreen
    let sf = screen.frame
    let p = FreePanel(contentRect: sf, styleMask: [.borderless, .nonactivatingPanel], backing: .buffered, defer: false)
    p.level = .screenSaver
    p.isOpaque = false; p.backgroundColor = .clear; p.hasShadow = false
    p.ignoresMouseEvents = true
    p.collectionBehavior = [.canJoinAllSpaces, .transient, .fullScreenAuxiliary]
    let ip = corner(on: screen)
    let target = NSPoint(x: ip.x - sf.minX, y: ip.y - sf.minY)
    dropScreen = screen
    _ = bw
    let v = FlightView(frame: NSRect(origin: .zero, size: sf.size), frames: orbFrames, fromLeft: side != "right", target: target)
    p.contentView = v
    p.setFrame(sf, display: false)
    p.orderFrontRegardless()
    jlog("screen=\(screen.localizedName) sf=\(sf) panel=\(p.frame) target=\(target) fromLeft=\(side != "right") visible=\(p.isVisible)")
    flight = p
    var shown = false
    v.onTick = { [weak self] e in
      if !shown { shown = true; self?.ping(); self?.showDrop(d, total: total, after: after) }
    }
    v.onDone = { [weak self] in p.close(); if self?.flight === p { self?.flight = nil } }
    v.start()
  }

  func replay() {
    jlog("replay received")
    URLSession.shared.dataTask(with: URL(string: BASE + "/api/status?short=1")!) { [weak self] data, _, _ in
      DispatchQueue.main.async {
        guard let self = self, let data = data, let e = try? JSONDecoder().decode(Status.self, from: data), let d = e.last else { return }
        self.fly(d, total: e.total, after: e.caught)
      }
    }.resume()
  }

  // landing corner: opposite the board (board on the left -> top-right corner)
  func corner(on screen: NSScreen) -> NSPoint {
    let sf = screen.frame
    return side == "right" ? NSPoint(x: sf.minX + 34, y: sf.maxY - 16) : NSPoint(x: sf.maxX - 34, y: sf.maxY - 16)
  }

  func remember(_ at: Double) { lastAt = at; UserDefaults.standard.set(at, forKey: "lastSeenAt") }

  // ---------------------------------------------------------------- the catch card
  func showDrop(_ d: LastCatch, total: Int, after: Int) {
    guard let bw = item.button?.window else { return }
    drop?.close()
    let W: CGFloat = 230, H: CGFloat = 100
    let ds = dropScreen ?? bw.screen ?? NSScreen.main!
    let ip = corner(on: ds)
    let icon = NSRect(x: ip.x - 10, y: ip.y - 12, width: 20, height: 24)
    let x = side == "right" ? ds.frame.minX + 12 : ds.frame.maxX - W - 12   // in the corner, on the ball's side
    let final = NSRect(x: x, y: ds.frame.maxY - 34 - H, width: W, height: H)
    let p = FreePanel(contentRect: final.offsetBy(dx: 0, dy: 24), styleMask: [.borderless, .nonactivatingPanel], backing: .buffered, defer: false)
    p.level = .statusBar
    p.isOpaque = false
    p.backgroundColor = .clear
    p.hasShadow = true
    p.collectionBehavior = [.canJoinAllSpaces, .transient]
    p.alphaValue = 0
    let fx = NSView(frame: NSRect(x: 0, y: 0, width: W, height: H))   // solid black
    fx.wantsLayer = true
    fx.layer?.backgroundColor = NSColor(calibratedRed: 0.03, green: 0.035, blue: 0.045, alpha: 1).cgColor
    fx.layer?.borderColor = NSColor(calibratedWhite: 1, alpha: 0.08).cgColor; fx.layer?.borderWidth = 1
    fx.layer?.cornerRadius = 14; fx.layer?.masksToBounds = true
    p.contentView = fx

    let iv = NSImageView(frame: NSRect(x: 10, y: 14, width: 72, height: 72))
    iv.imageScaling = .scaleProportionallyUpOrDown
    iv.animates = true
    iv.wantsLayer = true
    iv.layer?.magnificationFilter = .nearest
    fx.addSubview(iv)
    if let path = d.image?.addingPercentEncoding(withAllowedCharacters: .urlPathAllowed), let u = URL(string: BASE + path) {
      URLSession.shared.dataTask(with: u) { data, _, _ in
        if let data = data, let img = NSImage(data: data) { DispatchQueue.main.async { iv.image = img } }
      }.resume()
    }
    func label(_ s: String, _ y: CGFloat, _ size: CGFloat, _ weight: NSFont.Weight, _ color: NSColor) -> NSTextField {
      let l = NSTextField(labelWithString: s)
      l.frame = NSRect(x: 90, y: y, width: W - 98, height: size + 6)
      l.font = .systemFont(ofSize: size, weight: weight); l.textColor = color
      l.lineBreakMode = .byTruncatingTail
      fx.addSubview(l); return l
    }
    _ = label(d.name + (d.shiny ? " ✦" : ""), 62, 13, .bold, .white)
    _ = label(d.rarity ?? "", 45, 11, .regular, NSColor(white: 0.75, alpha: 1))
    let tag = label(d.isNew ? "New!" : "Again!", 26, 11, .semibold, d.isNew ? NSColor(calibratedRed: 0.44, green: 0.83, blue: 0.78, alpha: 1) : NSColor(white: 0.8, alpha: 1))
    let foot = label("Caught on the board", 8, 10, .regular, NSColor(white: 0.6, alpha: 1))
    _ = tag
    p.orderFrontRegardless()
    drop = p
    NSAnimationContext.runAnimationGroup { c in c.duration = 0.35; c.timingFunction = CAMediaTimingFunction(name: .easeOut); p.animator().setFrame(final, display: true); p.animator().alphaValue = 1 }

    // 1.9 s: it gets filed into the dex (the card heads for the icon)
    DispatchQueue.main.asyncAfter(deadline: .now() + 1.9) {
      foot.stringValue = "Added to the dex · \(after) / \(total)"
      NSAnimationContext.runAnimationGroup({ c in
        c.duration = 0.25
        iv.animator().frame = NSRect(x: 30, y: 60, width: 20, height: 20)
        iv.animator().alphaValue = 0
      })
    }
    DispatchQueue.main.asyncAfter(deadline: .now() + 2.3) { [weak self] in
      self?.setCount(after, total)
      self?.ping()
    }
    DispatchQueue.main.asyncAfter(deadline: .now() + 3.6) { [weak self] in
      let tiny = NSRect(x: icon.midX - 10, y: icon.minY - 4, width: 20, height: 8)
      NSAnimationContext.runAnimationGroup({ c in c.duration = 0.35; p.animator().setFrame(tiny, display: true); p.animator().alphaValue = 0 },
                                           completionHandler: { p.close(); if self?.drop === p { self?.drop = nil } })
    }
  }

  // small icon bounce when the counter goes up
  func ping() {
    guard let b = item.button else { return }
    b.wantsLayer = true
    let a = CAKeyframeAnimation(keyPath: "transform.scale")
    a.values = [1, 1.25, 0.95, 1]; a.duration = 0.4
    b.layer?.add(a, forKey: "ping")
  }
}

// transparent full-screen view: the ball enters from the board-side edge, makes a gentle arc
// across the screen (Core Animation, smooth), slows down, shrinks and lands in the icon.
final class FlightView: NSView {
  let frames: [CGImage]; let fromLeft: Bool; let target: NSPoint
  var onTick: ((Double) -> Void)?; var onDone: (() -> Void)?
  let FLY = 2.1, LAND = 0.55
  init(frame: NSRect, frames: [CGImage], fromLeft: Bool, target: NSPoint) {
    self.frames = frames; self.fromLeft = fromLeft; self.target = target
    super.init(frame: frame)
    wantsLayer = true
  }
  required init?(coder: NSCoder) { fatalError() }
  func start() {
    guard let root = layer else { return }
    let W = bounds.width, H = bounds.height
    let n = CGFloat(frames[0].width)
    let big = max(n * 3, (min(W, H) * 0.075 / n).rounded() * n)
    let ball = CALayer()
    ball.contents = frames[0]
    ball.magnificationFilter = .nearest
    ball.minificationFilter = .trilinear
    ball.bounds = CGRect(x: 0, y: 0, width: big, height: big)
    ball.shadowColor = NSColor.black.cgColor; ball.shadowOpacity = 0.35; ball.shadowRadius = 6; ball.shadowOffset = CGSize(width: 0, height: -4)
    let p0 = CGPoint(x: fromLeft ? -big : W + big, y: H * 0.32)
    ball.position = target
    root.addSublayer(ball)

    // arc: starts low on the board side, rises while crossing, gently comes down onto the icon
    let path = CGMutablePath()
    path.move(to: p0)
    path.addCurve(to: target,
                  control1: CGPoint(x: p0.x + (target.x - p0.x) * 0.35, y: H * 0.78),
                  control2: CGPoint(x: target.x - (target.x - p0.x) * 0.12, y: target.y + H * 0.10))
    let move = CAKeyframeAnimation(keyPath: "position")
    move.path = path
    move.calculationMode = .paced
    move.timingFunction = CAMediaTimingFunction(controlPoints: 0.35, 0.0, 0.25, 1.0)
    let spin = CABasicAnimation(keyPath: "transform.rotation.z")
    spin.fromValue = 0; spin.toValue = (fromLeft ? -1 : 1) * Double.pi * 4
    spin.timingFunction = CAMediaTimingFunction(controlPoints: 0.2, 0.0, 0.2, 1.0)
    let shrink = CAKeyframeAnimation(keyPath: "transform.scale")
    shrink.values = [1, 1, n / big]; shrink.keyTimes = [0, 0.55, 1]
    shrink.timingFunctions = [CAMediaTimingFunction(name: .linear), CAMediaTimingFunction(name: .easeInEaseOut)]
    let shadow = CABasicAnimation(keyPath: "shadowOpacity"); shadow.fromValue = 0.35; shadow.toValue = 0
    let fly = CAAnimationGroup()
    fly.animations = [move, spin, shrink, shadow]
    fly.duration = FLY
    fly.isRemovedOnCompletion = false; fly.fillMode = .forwards
    ball.transform = CATransform3DMakeScale(n / big, n / big, 1)
    ball.shadowOpacity = 0
    ball.add(fly, forKey: "fly")

    // landing: a little squash, then the ball melts into the icon + sparkles
    DispatchQueue.main.asyncAfter(deadline: .now() + FLY) { [weak self] in
      guard let self = self else { return }
      self.onTick?(self.FLY)
      let k = n / big
      let squash = CAKeyframeAnimation(keyPath: "transform")
      squash.values = [CATransform3DMakeScale(k, k, 1), CATransform3DMakeScale(k * 1.35, k * 0.75, 1), CATransform3DMakeScale(k * 0.9, k * 1.1, 1), CATransform3DMakeScale(k * 0.6, k * 0.6, 1)].map { NSValue(caTransform3D: $0) }
      squash.keyTimes = [0, 0.3, 0.6, 1]
      let fade = CAKeyframeAnimation(keyPath: "opacity"); fade.values = [1, 1, 0]; fade.keyTimes = [0, 0.5, 1]
      let land = CAAnimationGroup(); land.animations = [squash, fade]; land.duration = self.LAND
      land.isRemovedOnCompletion = false; land.fillMode = .forwards
      ball.add(land, forKey: "land")
      self.sparkles(root)
    }
    DispatchQueue.main.asyncAfter(deadline: .now() + FLY + LAND + 0.1) { [weak self] in self?.onDone?() }
  }
  func sparkles(_ root: CALayer) {
    for i in 0..<8 {
      let a = Double(i) * .pi / 4
      let sp = CALayer()
      sp.bounds = CGRect(x: 0, y: 0, width: 4, height: 4)
      sp.backgroundColor = (i % 2 == 0 ? NSColor.white : NSColor(calibratedRed: 1, green: 0.81, blue: 0.29, alpha: 1)).cgColor
      sp.position = target; sp.opacity = 0
      root.addSublayer(sp)
      let mv = CABasicAnimation(keyPath: "position")
      mv.fromValue = NSValue(point: target); mv.toValue = NSValue(point: NSPoint(x: target.x + cos(a) * 26, y: target.y + sin(a) * 26))
      mv.timingFunction = CAMediaTimingFunction(name: .easeOut)
      let op = CAKeyframeAnimation(keyPath: "opacity"); op.values = [1, 1, 0]; op.keyTimes = [0, 0.4, 1]
      let sc = CABasicAnimation(keyPath: "transform.scale"); sc.fromValue = 1.2; sc.toValue = 0.3
      let g = CAAnimationGroup(); g.animations = [mv, op, sc]; g.duration = 0.5
      g.isRemovedOnCompletion = false; g.fillMode = .forwards
      sp.add(g, forKey: "s")
    }
  }
}

let app = NSApplication.shared
let delegate = App()
app.delegate = delegate
app.setActivationPolicy(.accessory)
app.run()
