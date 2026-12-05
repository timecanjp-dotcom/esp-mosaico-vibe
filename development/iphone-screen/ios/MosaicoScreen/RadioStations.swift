import UIKit

private struct RadioStation {
    let name: String
    let address: String
}

private struct RadioCatalog {
    static let prefix = "mosaico-radio-v1\n"
    static let limit = 16
    static let maxBytes = prefix.utf8.count + limit * (61 + 256)
    let revision: String
    let stations: [RadioStation]

    static func station(name: String, address: String) -> RadioStation? {
        guard !name.isEmpty, name.utf8.count <= 60,
              !name.unicodeScalars.contains(where: { $0.value < 32 || $0.value == 127 }),
              address.hasPrefix("https://"), address.utf8.count <= 255,
              address.utf8.allSatisfy({ (33...126).contains($0) && $0 != 92 && $0 != 35 }),
              let url = URLComponents(string: address), let host = url.host, !host.isEmpty,
              url.user == nil, url.password == nil, !url.path.isEmpty else { return nil }
        return RadioStation(name: name, address: address)
    }

    static func encode(_ stations: [RadioStation]) -> Data {
        Data((prefix + stations.map { "\($0.name)\t\($0.address)\n" }.joined()).utf8)
    }

    static func decode(_ data: Data, revision: String) throws -> RadioCatalog {
        guard let text = String(data: data, encoding: .utf8), text.hasPrefix(prefix),
              text.hasSuffix("\n") else { throw RadioClient.Failure.format }
        let rows = text.dropFirst(prefix.count).split(separator: "\n", omittingEmptySubsequences: false).dropLast()
        guard rows.count <= limit else { throw RadioClient.Failure.format }
        let stations = try rows.map { row in
            let pair = row.split(separator: "\t", omittingEmptySubsequences: false)
            guard pair.count == 2, let station = station(name: String(pair[0]), address: String(pair[1])) else {
                throw RadioClient.Failure.format
            }
            return station
        }
        return RadioCatalog(revision: revision, stations: stations)
    }
}

private final class RadioClient: NSObject, URLSessionTaskDelegate {
    private static let protocolHeader = "X-Mosaico-Radio"

    enum Failure: LocalizedError {
        case unavailable, conflict, format, save
        var errorDescription: String? {
            switch self {
            case .unavailable: return "连接 Mosaico-Screen 后刷新开发板电台。"
            case .conflict: return "板上列表已变动。已刷新，请核对后重新修改。"
            case .format: return "电台名称或地址格式有误。请使用 HTTPS 直播直链。"
            case .save: return "开发板未能保存这次修改，请重试。"
            }
        }
    }

    private let session = BoardHotspot.session(requestTimeout: 4, resourceTimeout: 8)

    func fetch(stations: [RadioStation]? = nil, revision: String? = nil) async throws -> RadioCatalog {
        var request = URLRequest(url: BoardHotspot.residentURL.appending(path: "radio/stations"))
        if let stations, let revision {
            request.httpMethod = "PUT"
            request.setValue("1", forHTTPHeaderField: Self.protocolHeader)
            request.setValue(revision, forHTTPHeaderField: "If-Match")
            request.setValue("text/plain; charset=utf-8", forHTTPHeaderField: "Content-Type")
            request.httpBody = RadioCatalog.encode(stations)
        }
        let (bytes, response) = try await session.bytes(for: request, delegate: self)
        guard let http = response as? HTTPURLResponse,
              http.value(forHTTPHeaderField: Self.protocolHeader) == "1" else { throw Failure.unavailable }
        switch http.statusCode {
        case 200: break
        case 400: throw Failure.format
        case 412: throw Failure.conflict
        default: throw Failure.save
        }
        guard let tag = http.value(forHTTPHeaderField: "ETag"),
              tag.range(of: #"\A"[a-f0-9]{8}"\z"#, options: .regularExpression) != nil else { throw Failure.format }
        var body = Data()
        for try await byte in bytes {
            guard body.count < RadioCatalog.maxBytes else { throw Failure.format }
            body.append(byte)
        }
        return try RadioCatalog.decode(body, revision: tag)
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                    newRequest request: URLRequest, completionHandler: @escaping (URLRequest?) -> Void) {
        completionHandler(nil)
    }
}

final class RadioStationsController: PlainPage {
    private let client = RadioClient()
    private let rows = UIStackView()
    private var status: UILabel!
    private var stationCount: UILabel!
    private var connected: UILabel!
    private var add: UIButton!
    private var refresh: UIButton!
    private var join: UIButton!
    private var snapshot: RadioCatalog?
    private var busy = false
    private var observer: NSObjectProtocol?

    override func viewDidLoad() {
        super.viewDidLoad()
        heading("电台管理")
        connected = text("● 开发板已连接", .subheadline)
        connected.textColor = ScreenTheme.ready
        connected.isHidden = true
        status = text("连接 Mosaico-Screen 即可管理开发板电台。", .subheadline, muted: true)
        stack.addArrangedSubview(connected)
        stack.addArrangedSubview(status)
        join = Graphite.button("连接开发板热点") { [weak self] in self?.load(joinHotspot: true) }
        stack.addArrangedSubview(join)

        let listHeading = text("板上电台", .headline)
        listHeading.accessibilityTraits.insert(.header)
        stationCount = text("", .footnote, muted: true)
        let listTitle = UIStackView(arrangedSubviews: [listHeading, stationCount])
        listTitle.spacing = 10
        listTitle.alignment = .center
        refresh = Graphite.button("刷新", symbol: "arrow.clockwise") { [weak self] in self?.load() }
        refresh.accessibilityLabel = "刷新板上列表"
        refresh.setContentHuggingPriority(.required, for: .horizontal)
        let toolbar = UIStackView(arrangedSubviews: [listTitle, refresh])
        toolbar.spacing = 12
        toolbar.alignment = .center

        rows.axis = .vertical
        rows.spacing = 0
        let list = UIScrollView()
        list.alwaysBounceVertical = false
        list.addSubview(rows)
        rows.translatesAutoresizingMaskIntoConstraints = false
        let contentHeight = list.heightAnchor.constraint(equalTo: rows.heightAnchor)
        contentHeight.priority = UILayoutPriority(749)
        NSLayoutConstraint.activate([
            rows.topAnchor.constraint(equalTo: list.contentLayoutGuide.topAnchor),
            rows.bottomAnchor.constraint(equalTo: list.contentLayoutGuide.bottomAnchor),
            rows.leadingAnchor.constraint(equalTo: list.contentLayoutGuide.leadingAnchor),
            rows.trailingAnchor.constraint(equalTo: list.contentLayoutGuide.trailingAnchor),
            rows.widthAnchor.constraint(equalTo: list.frameLayoutGuide.widthAnchor),
            list.heightAnchor.constraint(lessThanOrEqualToConstant: 250),
            contentHeight,
        ])
        stack.addArrangedSubview(Graphite.panel([toolbar, Graphite.divider(), list]))
        add = primaryAction("添加电台", symbol: "plus") { [weak self] in self?.edit(at: nil) }
        stack.addArrangedSubview(Graphite.link(
            "在哪里找在线收音地址？", subtitle: "查找可直接播放的直播链接", symbol: "questionmark.circle"
        ) { [weak self] in self?.showStationAddressHelp() })
        observer = NotificationCenter.default.addObserver(forName: UIApplication.didBecomeActiveNotification,
            object: nil, queue: .main) { [weak self] _ in
            guard let self, self.viewIfLoaded?.window != nil else { return }
            self.load()
        }
        load()
    }

    deinit {
        if let observer { NotificationCenter.default.removeObserver(observer) }
    }

    private func showStationAddressHelp() {
        let help = RadioAddressHelpController()
        help.onOpenFailure = { [weak self] in
            self?.status.text = "无法打开 Radio Browser，请在浏览器中搜索 Radio Browser。"
            self?.status.isHidden = false
        }
        help.modalPresentationStyle = .pageSheet
        if let sheet = help.sheetPresentationController {
            if traitCollection.preferredContentSizeCategory.isAccessibilityCategory {
                sheet.detents = [.large()]
            } else {
                sheet.detents = [.custom { $0.maximumDetentValue * 0.79 }, .large()]
            }
            sheet.prefersGrabberVisible = true
            sheet.preferredCornerRadius = 28
        }
        present(help, animated: true)
    }

    private func render() {
        add.isEnabled = !busy && (snapshot?.stations.count ?? RadioCatalog.limit) < RadioCatalog.limit
        join.isEnabled = !busy
        join.isHidden = snapshot != nil
        refresh.isEnabled = !busy
        connected.isHidden = snapshot == nil
        status.isHidden = status.text?.isEmpty != false
        stationCount.text = snapshot.map { "\($0.stations.count) 个" }
        for row in rows.arrangedSubviews {
            rows.removeArrangedSubview(row)
            row.removeFromSuperview()
        }
        guard let snapshot, !snapshot.stations.isEmpty else {
            let label = text(snapshot == nil ? "连接开发板后显示电台" : "板上暂无电台", .subheadline, muted: true)
            label.heightAnchor.constraint(greaterThanOrEqualToConstant: 52).isActive = true
            rows.addArrangedSubview(label)
            return
        }
        for (index, station) in snapshot.stations.enumerated() {
            let row = Graphite.link(station.name, subtitle: station.address,
                                    symbol: "antenna.radiowaves.left.and.right") { [weak self] in
                self?.edit(at: index)
            }
            row.isEnabled = !busy
            row.accessibilityHint = "修改或删除电台"
            row.subtitleLabel?.numberOfLines = 2
            if index > 0 { rows.addArrangedSubview(Graphite.divider()) }
            rows.addArrangedSubview(row)
        }
    }

    private func load(joinHotspot: Bool = false) {
        guard !busy else { return }
        busy = true
        status.text = !joinHotspot ? "正在读取板上列表…" : "请在系统弹窗中确认加入 Wi-Fi…"
        render()
        Task {
            defer { busy = false; render() }
            do {
                if joinHotspot {
                    try await BoardWiFi.shared.joinScreenHotspot()
                    snapshot = try await BoardWiFi.shared.afterJoining { try await client.fetch() }
                } else {
                    snapshot = try await client.fetch()
                }
                status.text = snapshot?.stations.isEmpty == true
                    ? "板上暂无电台，可以添加第一个电台。"
                    : snapshot?.stations.count == RadioCatalog.limit ? "已达到 16 个电台上限。" : nil
            } catch {
                snapshot = nil
                status.text = error is URLError ? RadioClient.Failure.unavailable.localizedDescription : error.localizedDescription
            }
        }
    }

    private func edit(at index: Int?) {
        guard !busy, let snapshot else { return }
        let station = index.map { snapshot.stations[$0] }
        let alert = UIAlertController(title: station == nil ? "添加电台" : "编辑电台",
            message: "支持 HTTPS MP3 直链和兼容的 .m3u8 直播地址。",
            preferredStyle: .alert)
        alert.addTextField { $0.placeholder = "电台名称"; $0.text = station?.name }
        alert.addTextField {
            $0.placeholder = "https://"
            $0.text = station?.address
            $0.keyboardType = .URL
            $0.autocapitalizationType = .none
            $0.autocorrectionType = .no
        }
        alert.addAction(UIAlertAction(title: "取消", style: .cancel))
        if let index {
            alert.addAction(UIAlertAction(title: "删除", style: .destructive) { [weak self] _ in
                var stations = snapshot.stations
                stations.remove(at: index)
                self?.save(stations, revision: snapshot.revision)
            })
        }
        alert.addAction(UIAlertAction(title: "保存", style: .default) { [weak self, weak alert] _ in
            guard let fields = alert?.textFields else { return }
            let name = fields[0].text?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
            let address = fields[1].text?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
            guard let station = RadioCatalog.station(name: name, address: address) else {
                self?.status.text = RadioClient.Failure.format.localizedDescription
                self?.status.isHidden = false
                return
            }
            var stations = snapshot.stations
            if let index { stations[index] = station } else { stations.append(station) }
            self?.save(stations, revision: snapshot.revision)
        })
        present(alert, animated: true)
    }

    private func save(_ stations: [RadioStation], revision: String) {
        guard !busy else { return }
        busy = true
        status.text = "正在保存到开发板…"
        render()
        Task {
            defer { busy = false; render() }
            do {
                snapshot = try await client.fetch(stations: stations, revision: revision)
                status.text = "已保存。若板端仍显示旧列表，请重新打开收音机。"
            } catch RadioClient.Failure.conflict {
                snapshot = try? await client.fetch()
                status.text = snapshot == nil ? "板上列表已变动，请先刷新。" : RadioClient.Failure.conflict.localizedDescription
            } catch {
                status.text = error is URLError ? "未收到保存确认，请刷新板上列表核对。" : error.localizedDescription
            }
        }
    }
}


private final class RadioAddressHelpController: PlainPage {
    var onOpenFailure: (() -> Void)?

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = ScreenTheme.surface
        stack.spacing = 18
        let title = text("在哪里找在线收音地址？", .largeTitle)
        title.accessibilityTraits.insert(.header)
        let close = Graphite.button("", symbol: "xmark") { [weak self] in self?.dismiss(animated: true) }
        close.accessibilityLabel = "关闭"
        close.widthAnchor.constraint(equalToConstant: 44).isActive = true
        let header = UIStackView(arrangedSubviews: [title, close])
        header.alignment = .top
        header.spacing = 14
        stack.addArrangedSubview(header)
        stack.setCustomSpacing(26, after: header)

        let instructions = [
            ("搜索电台", "到 Radio Browser 搜索台名，或去电台官网查找公开的直播流。"),
            ("复制直播直链", "地址要以 https:// 开头，支持 MP3 直链或兼容的 .m3u8。网页播放器链接无法播放。"),
            ("回到「添加电台」", "填入电台名称和复制的链接，再保存到开发板。"),
        ]
        for (index, instruction) in instructions.enumerated() {
            if index > 0 { line() }
            let number = text("\(index + 1)", .subheadline)
            number.textAlignment = .center
            number.textColor = ScreenTheme.accent
            number.backgroundColor = ScreenTheme.accentSurface
            number.layer.cornerRadius = 9
            number.clipsToBounds = true
            number.widthAnchor.constraint(equalToConstant: 35).isActive = true
            number.heightAnchor.constraint(greaterThanOrEqualToConstant: 32).isActive = true
            let label = text(instruction.0, .headline)
            label.accessibilityTraits.insert(.header)
            let content = UIStackView(arrangedSubviews: [label, text(instruction.1, .subheadline, muted: true)])
            content.axis = .vertical
            content.spacing = 6
            let step = UIStackView(arrangedSubviews: [number, content])
            step.alignment = .top
            step.spacing = 13
            stack.addArrangedSubview(step)
        }
        let open = primaryAction("打开 Radio Browser", symbol: "arrow.up.right") { [weak self] in
            guard let self, let url = URL(string: "https://www.radio-browser.info/search") else { return }
            let failure = onOpenFailure
            UIApplication.shared.open(url, options: [:]) { [weak self] opened in
                if !opened {
                    self?.dismiss(animated: true, completion: failure)
                }
            }
        }
        open.accessibilityHint = "将在浏览器中打开"
        let caption = text("将在浏览器中打开", .footnote, muted: true)
        caption.textAlignment = .center
        stack.addArrangedSubview(caption)
        stack.setCustomSpacing(8, after: open)
    }
}
