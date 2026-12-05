import AVFoundation
import UIKit

private struct BoardRecordingInfo: Decodable {
    let bytes: Int
    let sha256: String
    let durationMs: Int
    let fileName: String
}

private struct BoardRecording: Decodable {
    let fileName: String
    let durationMs: Int
}

private enum BoardRecordingError: LocalizedError {
    case unavailable, invalidResponse

    var errorDescription: String? {
        switch self {
        case .unavailable: return "请连接开发板热点 Mosaico-Screen。"
        case .invalidResponse: return "开发板返回了无效的录音信息。"
        }
    }
}

private enum BoardRecordingClient {
    private static func request(_ resource: String, file: String) -> URLRequest {
        var url = URLComponents(url: BoardHotspot.residentURL.appending(path: "recording/" + resource),
                                resolvingAgainstBaseURL: false)!
        url.queryItems = [URLQueryItem(name: "file", value: file)]
        return URLRequest(url: url.url!)
    }

    static func list() async throws -> [BoardRecording] {
        let client = BoardHotspot.session(requestTimeout: 5, resourceTimeout: 8)
        defer { client.finishTasksAndInvalidate() }
        let (data, response) = try await client.data(from: BoardHotspot.residentURL.appending(path: "recordings"))
        try check(response)
        guard data.count <= 4096 else { throw BoardRecordingError.invalidResponse }
        let entries = try JSONDecoder().decode([BoardRecording].self, from: data)
        guard entries.count <= 32, Set(entries.map(\.fileName)).count == entries.count, entries.allSatisfy({
            !$0.fileName.isEmpty && $0.fileName.utf8.count <= 40 &&
            $0.fileName.range(of: #"\A[a-zA-Z0-9_-]+\.wav\z"#, options: .regularExpression) != nil &&
            (1...RecordingImport.maximumDurationMs).contains($0.durationMs)
        }) else { throw BoardRecordingError.invalidResponse }
        return entries
    }

    private static func check(_ response: URLResponse) throws {
        guard let http = response as? HTTPURLResponse else { throw BoardRecordingError.invalidResponse }
        switch http.statusCode {
        case 200: return
        default: throw BoardRecordingError.unavailable
        }
    }

    private static func info(_ session: URLSession, file: String) async throws -> BoardRecordingInfo {
        var probe = request("info", file: file)
        probe.timeoutInterval = 3
        let (data, response) = try await session.data(for: probe)
        try check(response)
        guard data.count < 512, let info = try? JSONDecoder().decode(BoardRecordingInfo.self, from: data),
              info.fileName == file, RecordingImport.validByteCounts.contains(info.bytes),
              (1...RecordingImport.maximumDurationMs).contains(info.durationMs) else {
            throw BoardRecordingError.invalidResponse
        }
        return info
    }

    static func download(file: String, to directory: URL) async throws -> (url: URL, info: BoardRecordingInfo) {
        let session = BoardHotspot.session(requestTimeout: 65, resourceTimeout: 75)
        defer { session.finishTasksAndInvalidate() }
        let metadata = try await info(session, file: file)
        try Task.checkCancellation()
        let (temporary, response) = try await session.download(for: request("audio", file: file))
        defer { try? FileManager.default.removeItem(at: temporary) }
        try Task.checkCancellation()
        try check(response)
        let url = try RecordingImport.save(temporary, in: directory, expectedBytes: metadata.bytes,
                                           expectedSHA256: metadata.sha256, fileName: metadata.fileName)
        return (url, metadata)
    }
}

final class RecordingModuleController: PlainPage {
    private let files = UIStackView()
    static let directory = URL.applicationSupportDirectory.appendingPathComponent("Recordings", isDirectory: true)
    private let directory = RecordingModuleController.directory
    private let selectionActions = UIStackView()
    private let shareSelectionButton = UIButton(type: .system)
    private let deleteSelectionButton = UIButton(type: .system)
    private var recordingURLs: [URL] = []
    private var selectedURLs: Set<URL> = []
    private let selectButton = Graphite.button("选择")
    private var recordingHeading: UILabel?
    private var isSelecting = false

    override func viewDidLoad() {
        super.viewDidLoad()
        let localHeading = text("本机录音", .largeTitle)
        localHeading.accessibilityTraits.insert(.header)
        recordingHeading = localHeading
        let local = UIStackView(arrangedSubviews: [localHeading, selectButton])
        local.spacing = 12
        local.alignment = .center
        selectButton.setContentHuggingPriority(.required, for: .horizontal)
        stack.addArrangedSubview(local)
        configureSelectionActions()
        files.axis = .vertical
        files.spacing = 0
        stack.addArrangedSubview(Graphite.panel([files], spacing: 0))
        reload()
    }

    override func viewIsAppearing(_ animated: Bool) {
        super.viewIsAppearing(animated)
        reload()
    }

    private func reload() {
        for item in files.arrangedSubviews { item.removeFromSuperview() }
        let urls = (try? FileManager.default.contentsOfDirectory(
            at: directory, includingPropertiesForKeys: [.creationDateKey], options: .skipsHiddenFiles
        )) ?? []
        recordingURLs = urls.filter { $0.pathExtension == "wav" }.sorted {
            creationDate($0) > creationDate($1)
        }
        selectedURLs.formIntersection(recordingURLs)
        if recordingURLs.isEmpty {
            let empty = text("暂无录音", .body, muted: true)
            empty.textAlignment = .center
            empty.heightAnchor.constraint(greaterThanOrEqualToConstant: 88).isActive = true
            empty.backgroundColor = ScreenTheme.surface
            empty.layer.cornerRadius = 16
            empty.clipsToBounds = true
            files.addArrangedSubview(empty)
        }
        for (index, url) in recordingURLs.enumerated() {
            let timestamp = RecordingImport.timestampStem(url.lastPathComponent)
            let title = timestamp ?? "录音 \(recordingURLs.count - index)"
            let button = UIButton(type: .system)
            var config = UIButton.Configuration.tinted()
            config.title = title
            if timestamp == nil {
                config.subtitle = creationDate(url).formatted(date: .abbreviated, time: .shortened)
            }
            config.baseForegroundColor = ScreenTheme.foreground
            config.baseBackgroundColor = ScreenTheme.surface
            config.image = UIImage(systemName: "waveform")
            config.imagePadding = 12
            config.titleAlignment = .leading
            config.cornerStyle = .fixed
            config.background.cornerRadius = 12
            config.imageColorTransformer = UIConfigurationColorTransformer { _ in ScreenTheme.accent }
            config.subtitleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { value in
                var value = value
                value.foregroundColor = ScreenTheme.secondary
                return value
            }
            if config.subtitle == nil { config.subtitle = "WAV" }
            config.contentInsets = NSDirectionalEdgeInsets(top: 14, leading: 10, bottom: 14, trailing: 10)
            button.configuration = config
            button.titleLabel?.numberOfLines = 0
            button.subtitleLabel?.numberOfLines = 0
            button.titleLabel?.adjustsFontForContentSizeCategory = true
            button.subtitleLabel?.adjustsFontForContentSizeCategory = true
            button.contentHorizontalAlignment = .leading
            button.heightAnchor.constraint(greaterThanOrEqualToConstant: 56).isActive = true
            updateRecordingSelection(button, url: url)
            button.addAction(UIAction { [weak self, weak button] _ in
                guard let self else { return }
                if isSelecting, let button {
                    if selectedURLs.remove(url) == nil { selectedURLs.insert(url) }
                    updateRecordingSelection(button, url: url)
                    refreshSelectionActions()
                    return
                }
                let detail = RecordingDetailController(url: url, name: title) { [weak self] in
                    self?.reload()
                }
                navigationController?.pushViewController(detail, animated: true)
            }, for: .touchUpInside)
            if index > 0 { files.addArrangedSubview(Graphite.divider()) }
            files.addArrangedSubview(button)
        }
        refreshSelectionActions()
    }

    private func configureSelectionActions() {
        selectButton.addTarget(self, action: #selector(toggleSelection), for: .touchUpInside)
        selectionActions.distribution = .fillEqually
        selectionActions.spacing = 12
        var share = UIButton.Configuration.tinted()
        share.title = "分享所选"
        share.image = UIImage(systemName: "square.and.arrow.up")
        share.imagePadding = 6
        share.baseForegroundColor = ScreenTheme.accent
        shareSelectionButton.configuration = share
        shareSelectionButton.addAction(UIAction { [weak self] _ in self?.shareSelection() }, for: .touchUpInside)
        var delete = share
        delete.title = "删除所选"
        delete.image = UIImage(systemName: "trash")
        delete.baseForegroundColor = UIColor(red: 1, green: 0.56, blue: 0.56, alpha: 1)
        deleteSelectionButton.configuration = delete
        deleteSelectionButton.addAction(UIAction { [weak self] _ in self?.confirmSelectionDeletion() }, for: .touchUpInside)
        for button in [shareSelectionButton, deleteSelectionButton] {
            button.heightAnchor.constraint(greaterThanOrEqualToConstant: 48).isActive = true
            selectionActions.addArrangedSubview(button)
        }
        stack.addArrangedSubview(selectionActions)
    }

    @objc private func toggleSelection() {
        guard isSelecting || !recordingURLs.isEmpty else { return }
        isSelecting.toggle()
        selectedURLs.removeAll()
        reload()
    }

    private func updateRecordingSelection(_ button: UIButton, url: URL) {
        guard isSelecting else { return }
        let selected = selectedURLs.contains(url)
        button.configuration?.image = UIImage(systemName: selected ? "checkmark.circle.fill" : "circle")
        if selected { button.accessibilityTraits.insert(.selected) }
        else { button.accessibilityTraits.remove(.selected) }
    }

    private func refreshSelectionActions() {
        let count = selectedURLs.count
        recordingHeading?.text = isSelecting ? "已选 \(count) 项" : "本机录音"
        selectButton.configuration?.title = isSelecting ? "完成" : "选择"
        selectButton.isEnabled = isSelecting || !recordingURLs.isEmpty
        selectionActions.isHidden = !isSelecting
        shareSelectionButton.isEnabled = count > 0
        deleteSelectionButton.isEnabled = count > 0
    }

    private func shareSelection() {
        let urls = recordingURLs.filter { selectedURLs.contains($0) }
        guard !urls.isEmpty else { return }
        let sheet = UIActivityViewController(activityItems: urls, applicationActivities: nil)
        sheet.popoverPresentationController?.sourceView = shareSelectionButton
        sheet.popoverPresentationController?.sourceRect = shareSelectionButton.bounds
        present(sheet, animated: true)
    }

    private func confirmSelectionDeletion() {
        let urls = recordingURLs.filter { selectedURLs.contains($0) }
        guard !urls.isEmpty else { return }
        let alert = UIAlertController(title: "删除 \(urls.count) 条录音？",
                                      message: "这将删除 iPhone 上选中的录音和对应文字稿。开发板上的原始录音会保留。",
                                      preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "取消", style: .cancel))
        alert.addAction(UIAlertAction(title: "删除", style: .destructive) { [weak self] _ in
            self?.deleteSelection(urls)
        })
        present(alert, animated: true)
    }

    private func deleteSelection(_ urls: [URL]) {
        var failed: Set<URL> = []
        for url in urls {
            do { try RecordingImport.removeSavedRecording(url) }
            catch { failed.insert(url) }
        }
        selectedURLs = failed
        isSelecting = !failed.isEmpty
        reload()
        let deleted = urls.count - failed.count
        if failed.isEmpty {
            let message = "已删除 \(deleted) 条录音。"
            UIAccessibility.post(notification: .announcement, argument: message)
        } else {
            let alert = UIAlertController(title: "部分录音未删除",
                                          message: "已删除 \(deleted) 条，\(failed.count) 条仍保留。可重试。",
                                          preferredStyle: .alert)
            alert.addAction(UIAlertAction(title: "好", style: .default))
            present(alert, animated: true)
        }
    }

    private func creationDate(_ url: URL) -> Date {
        (try? url.resourceValues(forKeys: [.creationDateKey]).creationDate) ?? .distantPast
    }

}

private final class RecordingPreview: Sendable {
    let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString, isDirectory: true)
    deinit { try? FileManager.default.removeItem(at: directory) }
}

final class BoardRecordingsController: UIViewController {
    private let directory = RecordingModuleController.directory
    private let layout = UIStackView()
    private let connection = UILabel()
    private let message = UILabel()
    private let files = UIStackView()
    private let record = Graphite.button("让开发板录音", primary: true)
    private let refresh = Graphite.button("刷新")
    private let join = Graphite.button("连接开发板热点")
    private let download = Graphite.button("下载录音", primary: true)
    private let playback = RecordingPlayerView()
    private let previewName = UILabel()
    private let savePreviewButton = Graphite.button("", symbol: "arrow.down.to.line")
    private lazy var previewPanel = Graphite.panel([previewHeader, playback], spacing: 8)
    private lazy var previewHeader = UIStackView(arrangedSubviews: [previewName, savePreviewButton])
    private var currentPreview: (file: RecordingPreview, url: URL, info: BoardRecordingInfo)?
    private var rows: [UIButton] = []
    private var entries: [BoardRecording] = []
    private var selected: Set<String> = []
    private var task: Task<Void, Never>?
    private var connected = false
    private var recording = false
    private var selecting = false
    private lazy var selectionItem = UIBarButtonItem(title: "多选", style: .plain, target: self,
                                                      action: #selector(toggleSelection))
    private var sharing: Bool { traitCollection.sceneCaptureState == .active }

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = ScreenTheme.background
        navigationItem.backButtonDisplayMode = .minimal
        navigationItem.rightBarButtonItems = [
            selectionItem,
            UIBarButtonItem(title: "本机录音", style: .plain, target: self, action: #selector(showLocal)),
        ]
        let heading = UILabel()
        heading.text = "开发板录音"
        heading.font = .preferredFont(forTextStyle: .largeTitle)
        heading.adjustsFontForContentSizeCategory = true
        heading.textColor = ScreenTheme.foreground
        heading.numberOfLines = 0
        heading.accessibilityTraits.insert(.header)
        connection.text = "● 开发板已连接"
        connection.textColor = ScreenTheme.ready
        connection.font = .preferredFont(forTextStyle: .subheadline)
        connection.adjustsFontForContentSizeCategory = true
        connection.numberOfLines = 0
        message.font = .preferredFont(forTextStyle: .footnote)
        message.adjustsFontForContentSizeCategory = true
        message.textColor = ScreenTheme.secondary
        message.numberOfLines = 0

        record.addAction(UIAction { [weak self] _ in self?.controlRecording() }, for: .touchUpInside)
        refresh.addAction(UIAction { [weak self] _ in self?.load() }, for: .touchUpInside)
        join.addAction(UIAction { [weak self] _ in self?.load(joinHotspot: true) }, for: .touchUpInside)
        download.addAction(UIAction { [weak self] _ in self?.saveSelection() }, for: .touchUpInside)
        files.axis = .vertical
        files.spacing = 8
        let header = UIStackView(arrangedSubviews: [message, refresh])
        header.alignment = .center
        header.spacing = 12
        refresh.setContentHuggingPriority(.required, for: .horizontal)
        refresh.setContentCompressionResistancePriority(.required, for: .horizontal)
        previewName.font = .preferredFont(forTextStyle: .subheadline)
        previewName.adjustsFontForContentSizeCategory = true
        previewName.textColor = ScreenTheme.foreground
        previewName.lineBreakMode = .byTruncatingMiddle
        previewHeader.alignment = .center
        previewHeader.spacing = 8
        savePreviewButton.widthAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
        savePreviewButton.setContentCompressionResistancePriority(.required, for: .horizontal)
        savePreviewButton.accessibilityLabel = "下载当前录音"
        savePreviewButton.addAction(UIAction { [weak self] _ in self?.saveCurrentPreview() }, for: .touchUpInside)
        let scroll = UIScrollView()
        [heading, connection, record, header, join, scroll, download].forEach(layout.addArrangedSubview)
        layout.axis = .vertical
        layout.spacing = 14
        layout.translatesAutoresizingMaskIntoConstraints = false
        files.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(layout)
        scroll.addSubview(files)
        let safe = view.safeAreaLayoutGuide
        let content = scroll.contentLayoutGuide
        NSLayoutConstraint.activate([
            layout.topAnchor.constraint(equalTo: safe.topAnchor, constant: 16),
            layout.leadingAnchor.constraint(equalTo: safe.leadingAnchor, constant: 24),
            layout.trailingAnchor.constraint(equalTo: safe.trailingAnchor, constant: -24),
            layout.bottomAnchor.constraint(equalTo: safe.bottomAnchor, constant: -12),
            files.topAnchor.constraint(equalTo: content.topAnchor),
            files.leadingAnchor.constraint(equalTo: content.leadingAnchor),
            files.trailingAnchor.constraint(equalTo: content.trailingAnchor),
            files.bottomAnchor.constraint(equalTo: content.bottomAnchor),
            files.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor),
        ])

        registerForTraitChanges([UITraitSceneCaptureState.self]) { (self: Self, _) in
            if self.sharing {
                self.task?.cancel()
                self.clearPreview()
                self.updateControls()
            } else {
                self.load()
            }
        }
        load()
    }

    override func viewDidDisappear(_ animated: Bool) {
        super.viewDidDisappear(animated)
        if isMovingFromParent { task?.cancel() }
        clearPreview()
        updateControls()
    }

    private func updateControls() {
        let available = task == nil && !sharing
        connection.isHidden = !connected
        join.isHidden = connected
        record.isEnabled = available && connected
        record.configuration?.title = recording ? "停止开发板录音" : "让开发板录音"
        selectionItem.isEnabled = available && !entries.isEmpty
        selectionItem.title = selecting ? "取消多选" : "多选"
        refresh.isEnabled = available
        join.isEnabled = available
        savePreviewButton.isEnabled = available
        download.isHidden = !selecting || entries.isEmpty
        download.isEnabled = available && !selected.isEmpty
        download.configuration?.title = selected.isEmpty ? "下载录音" : "下载录音（\(selected.count)）"
        for (entry, row) in zip(entries, rows) {
            let marked = selected.contains(entry.fileName)
            row.isEnabled = available
            let symbol = currentPreview?.info.fileName == entry.fileName ? "waveform" : "play.circle"
            row.configuration?.image = UIImage(systemName: selecting
                ? (marked ? "checkmark.circle.fill" : "circle") : symbol)
            if marked { row.accessibilityTraits.insert(.selected) }
            else { row.accessibilityTraits.remove(.selected) }
        }
        if sharing { message.text = "请先在控制中心停止投屏，再从开发板导入录音。" }
    }

    private func load(joinHotspot: Bool = false) {
        guard task == nil, !sharing else { updateControls(); return }
        message.text = joinHotspot ? "请在系统弹窗中确认加入 Wi-Fi…" : "正在读取开发板录音…"
        task = Task {
            defer { task = nil; updateControls() }
            do {
                let result: [BoardRecording]
                if joinHotspot {
                    try await BoardWiFi.shared.joinScreenHotspot()
                    message.text = "正在读取开发板录音…"
                    result = try await BoardWiFi.shared.afterJoining { try await BoardRecordingClient.list() }
                } else {
                    result = try await BoardRecordingClient.list()
                }
                try Task.checkCancellation()
                connected = true
                entries = result
                selected.formIntersection(result.map(\.fileName))
                message.text = entries.isEmpty ? "开发板上暂无录音。" : "点录音试听，或使用「多选」批量下载。"
            } catch {
                connected = false
                entries.removeAll()
                selected.removeAll()
                message.text = error is URLError ? BoardRecordingError.unavailable.localizedDescription : error.localizedDescription
            }
            refreshRows()
        }
        updateControls()
    }

    private func refreshRows() {
        rows.forEach { $0.removeFromSuperview() }
        rows = entries.map { entry in
            let button = Graphite.button(entry.fileName, symbol: "play.circle") { [weak self] in
                guard let self else { return }
                if selecting {
                    if !selected.insert(entry.fileName).inserted { selected.remove(entry.fileName) }
                    updateControls()
                } else {
                    preview(entry)
                }
            }
            button.configuration?.subtitle = "\(entry.durationMs / 1000) 秒"
            button.configuration?.subtitleLineBreakMode = .byWordWrapping
            button.contentHorizontalAlignment = .leading
            return button
        }
        rows.forEach(files.addArrangedSubview)
    }

    @objc private func toggleSelection() {
        selecting.toggle()
        clearPreview()
        selected.removeAll()
        updateControls()
    }

    @objc private func showLocal() {
        navigationController?.pushViewController(RecordingModuleController(), animated: true)
    }

    private func controlRecording() {
        guard task == nil, !sharing else { return }
        let stopping = recording
        message.text = stopping ? "正在停止录音…" : "正在启动开发板录音…"
        task = Task {
            var refreshAfterStop = false
            defer {
                task = nil
                if refreshAfterStop { load() }
                else { updateControls() }
            }
            do {
                try await BoardHotspot.perform(stopping ? "record-stop" : "record")
                recording = !stopping
                refreshAfterStop = stopping
                if !stopping { message.text = "开发板正在录音。" }
            } catch { message.text = error.localizedDescription }
        }
        updateControls()
    }

    private func preview(_ entry: BoardRecording) {
        guard task == nil, !sharing else { return }
        if currentPreview?.info.fileName == entry.fileName {
            playback.togglePlayback()
            return
        }
        clearPreview()
        message.text = "正在加载录音…"
        let file = RecordingPreview()
        task = Task {
            defer { task = nil; updateControls() }
            do {
                let item = try await BoardRecordingClient.download(file: entry.fileName, to: file.directory)
                try Task.checkCancellation()
                guard navigationController?.topViewController === self else { return }
                try playback.open(item.url)
                currentPreview = (file, item.url, item.info)
                previewName.text = entry.fileName
                layout.insertArrangedSubview(previewPanel, at: layout.arrangedSubviews.count - 1)
                message.text = "点录音试听，或使用「多选」批量下载。"
                playback.togglePlayback()
            } catch {
                message.text = Task.isCancelled ? "录音加载已取消。" : error.localizedDescription
            }
        }
        updateControls()
    }

    private func clearPreview() {
        playback.close()
        previewPanel.removeFromSuperview()
        currentPreview = nil
    }

    private func saveCurrentPreview() {
        guard task == nil, let item = currentPreview else { return }
        let destination = directory
        task = Task {
            defer { task = nil; updateControls() }
            do {
                _ = try await Task.detached {
                    try withExtendedLifetime(item.file) {
                        try RecordingImport.save(item.url, in: destination, expectedBytes: item.info.bytes,
                                                 expectedSHA256: item.info.sha256, fileName: item.info.fileName)
                    }
                }.value
                message.text = "已保存到本机录音。"
            } catch { message.text = error.localizedDescription }
        }
        updateControls()
    }

    private func saveSelection() {
        let requested = entries.filter { selected.contains($0.fileName) }
        guard task == nil, !sharing, !requested.isEmpty else { return }
        task = Task {
            defer { task = nil; updateControls() }
            for (index, entry) in requested.enumerated() {
                message.text = "正在下载 \(index + 1)/\(requested.count)…"
                do {
                    _ = try await BoardRecordingClient.download(file: entry.fileName, to: directory)
                    selected.remove(entry.fileName)
                    updateControls()
                } catch {
                    let reason = error is URLError ? BoardRecordingError.unavailable.localizedDescription : error.localizedDescription
                    message.text = Task.isCancelled ? "录音下载已取消。" : "已保存 \(index) 条。\(reason)"
                    return
                }
            }
            message.text = "已保存 \(requested.count) 条录音。"
        }
        updateControls()
    }
}

private final class RecordingPlaybackSession: @unchecked Sendable {
    static let shared = RecordingPlaybackSession()

    private let queue = DispatchQueue(label: "Mosaico.RecordingPlaybackSession")
    // Read and changed only on queue.
    private var owner: UUID?

    func activate(for request: UUID, completion: @escaping @MainActor (Bool) -> Void) {
        queue.async {
            let session = AVAudioSession.sharedInstance()
            let activated: Bool
            do {
                try session.setCategory(.playback, mode: .default)
                try session.setActive(true)
                self.owner = request
                activated = true
            } catch {
                activated = false
            }
            DispatchQueue.main.async { completion(activated) }
        }
    }

    func deactivate(for request: UUID) {
        queue.async {
            guard self.owner == request else { return }
            try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
            self.owner = nil
        }
    }
}

private final class RecordingPlayerView: UIStackView, AVAudioPlayerDelegate {
    private var player: AVAudioPlayer?
    private let playButton = Graphite.button("播放录音", symbol: "play.fill", primary: true)
    private let seekBar = UISlider()
    private let elapsed = UILabel()
    private let duration = UILabel()
    private let result = UILabel()
    private var playbackTimer: Timer?
    private var playbackRequest: UUID?

    init() {
        super.init(frame: .zero)
        axis = .vertical
        spacing = 4
        playButton.addAction(UIAction { [weak self] _ in self?.togglePlayback() }, for: .touchUpInside)
        addArrangedSubview(playButton)
        seekBar.accessibilityLabel = "播放进度"
        seekBar.minimumTrackTintColor = ScreenTheme.accent
        seekBar.addAction(UIAction { [weak self] _ in
            guard let self, let player else { return }
            player.currentTime = TimeInterval(seekBar.value)
            updatePlaybackPosition()
        }, for: .valueChanged)
        addArrangedSubview(seekBar)
        let times = UIStackView(arrangedSubviews: [elapsed, duration])
        times.distribution = .fillEqually
        duration.textAlignment = .right
        for label in [elapsed, duration] {
            label.font = .preferredFont(forTextStyle: .footnote)
            label.adjustsFontForContentSizeCategory = true
            label.textColor = ScreenTheme.secondary
            label.accessibilityElementsHidden = true
        }
        addArrangedSubview(times)
        result.numberOfLines = 0
        result.font = .preferredFont(forTextStyle: .footnote)
        result.adjustsFontForContentSizeCategory = true
        result.textColor = ScreenTheme.secondary
        addArrangedSubview(result)
    }
    required init(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    func open(_ url: URL) throws {
        stop()
        let player = try AVAudioPlayer(contentsOf: url)
        self.player = player
        player.delegate = self
        seekBar.maximumValue = Float(player.duration)
        playButton.isEnabled = true
        seekBar.isEnabled = true
        result.text = nil
        updatePlaybackPosition()
    }

    func reportUnreadable() {
        playButton.isEnabled = false
        seekBar.isEnabled = false
        result.text = "无法读取录音。"
    }

    func stop() {
        guard let player else { return }
        player.stop()
        finishPlayback(player)
    }

    func close() {
        stop()
        player = nil
    }

    private func setPlayButton(_ title: String, symbol: String) {
        playButton.configuration?.title = title
        playButton.configuration?.image = UIImage(systemName: symbol)
    }

    func togglePlayback() {
        guard let player, playButton.isEnabled else { return }
        if player.isPlaying {
            player.pause()
            deactivatePlaybackSession()
            stopPlaybackTimer()
            updatePlaybackPosition()
            setPlayButton("继续播放", symbol: "play.fill")
            return
        }
        if player.currentTime >= player.duration { player.currentTime = 0 }
        let request = UUID()
        playbackRequest = request
        playButton.isEnabled = false
        RecordingPlaybackSession.shared.activate(for: request) { [weak self] activated in
            guard let self, playbackRequest == request else { return }
            playButton.isEnabled = true
            guard activated else {
                deactivatePlaybackSession()
                result.text = "无法启用音频输出，请检查当前音频设备后重试。"
                return
            }
            result.text = nil
            startPlayback(player)
        }
    }

    private func startPlayback(_ player: AVAudioPlayer) {
        guard player.play() else {
            deactivatePlaybackSession()
            result.text = "无法开始播放，请重试。"
            return
        }
        setPlayButton("暂停播放", symbol: "pause.fill")
        let timer = Timer(timeInterval: 0.2, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.refreshPlayback() }
        }
        RunLoop.main.add(timer, forMode: .common)
        playbackTimer = timer
    }

    func audioPlayerDidFinishPlaying(_ player: AVAudioPlayer, successfully flag: Bool) {
        guard player === self.player else { return }
        finishPlayback(player)
        if !flag { result.text = "播放已中断，请重试。" }
    }

    func audioPlayerDecodeErrorDidOccur(_ player: AVAudioPlayer, error: Error?) {
        guard player === self.player else { return }
        player.stop()
        finishPlayback(player)
        result.text = "无法解码这段录音，请重新从开发板导入。"
    }

    private func finishPlayback(_ player: AVAudioPlayer) {
        stopPlaybackTimer()
        deactivatePlaybackSession()
        player.currentTime = 0
        updatePlaybackPosition()
        setPlayButton("播放录音", symbol: "play.fill")
    }

    private func deactivatePlaybackSession() {
        guard let request = playbackRequest else { return }
        playbackRequest = nil
        playButton.isEnabled = true
        RecordingPlaybackSession.shared.deactivate(for: request)
    }

    private func stopPlaybackTimer() {
        playbackTimer?.invalidate()
        playbackTimer = nil
    }

    private func refreshPlayback() {
        guard player?.isPlaying == true else {
            stopPlaybackTimer()
            deactivatePlaybackSession()
            updatePlaybackPosition()
            setPlayButton("继续播放", symbol: "play.fill")
            return
        }
        updatePlaybackPosition()
    }

    private func updatePlaybackPosition() {
        let position = player?.currentTime ?? 0
        let length = player?.duration ?? 0
        if !seekBar.isTracking { seekBar.value = Float(position) }
        elapsed.text = Self.timeString(position)
        duration.text = Self.timeString(length)
        seekBar.accessibilityValue = "\(Self.timeString(position)) / \(Self.timeString(length))"
    }

    private static func timeString(_ time: TimeInterval) -> String {
        let seconds = Int(time)
        return String(format: "%02d:%02d", seconds / 60, seconds % 60)
    }

}

private final class RecordingDetailController: PlainPage {
    private let url: URL
    private let name: String
    private let onDelete: () -> Void
    private let playback = RecordingPlayerView()
    private var transcribeButton: UIButton?
    private var copyButton: UIButton?
    private var shareButton: UIButton?
    private let result = UILabel()
    private let transcriptLabel = UILabel()
    private var processing = false

    init(url: URL, name: String, onDelete: @escaping () -> Void) {
        self.url = url
        self.name = name
        self.onDelete = onDelete
        super.init(nibName: nil, bundle: nil)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func viewDidLoad() {
        super.viewDidLoad()
        title = name
        stack.addArrangedSubview(playback)
        do { try playback.open(url) }
        catch { playback.reportUnreadable() }
        let deleteItem = UIBarButtonItem(image: UIImage(systemName: "trash"), style: .plain,
                                         target: self, action: #selector(confirmDeletion))
        deleteItem.accessibilityLabel = "删除录音"
        navigationItem.rightBarButtonItem = deleteItem
        let share = action("分享录音") { [weak self] in self?.shareRecording() }
        shareButton = share
        stack.setCustomSpacing(24, after: share)
        section("语音转文字")
        transcribeButton = action("转写") { [weak self] in self?.chooseLanguage() }
        copyButton = action("复制全文") { [weak self] in self?.copyTranscript() }
        for label in [result, transcriptLabel] {
            label.numberOfLines = 0
            label.font = .preferredFont(forTextStyle: .body)
            label.adjustsFontForContentSizeCategory = true
            label.textColor = label === result ? ScreenTheme.secondary : ScreenTheme.foreground
            stack.addArrangedSubview(label)
        }
        let data = try? Data(contentsOf: transcriptURL)
        showTranscript(data.flatMap { try? JSONDecoder().decode(RecordingTranscript.self, from: $0) })
    }

    override func viewDidDisappear(_ animated: Bool) {
        super.viewDidDisappear(animated)
        playback.stop()
    }

    private func chooseLanguage() {
        guard !processing else { return }
        guard #available(iOS 26.0, *) else {
            result.text = "本地转写需要 iOS 26 或更新版本。"
            return
        }
        let alert = UIAlertController(title: "录音语言", message: nil, preferredStyle: .alert)
        for (label, identifier) in [("中文", "zh-CN"), ("日本語", "ja-JP"), ("English", "en-US")] {
            alert.addAction(UIAlertAction(title: label, style: .default) { [weak self] _ in
                self?.transcribe(Locale(identifier: identifier))
            })
        }
        alert.addAction(UIAlertAction(title: "取消", style: .cancel))
        present(alert, animated: true)
    }

    private var transcriptURL: URL { RecordingImport.transcriptURL(for: url) }

    @available(iOS 26.0, *)
    private func transcribe(_ locale: Locale) {
        guard !processing else { return }
        processing = true
        transcribeButton?.isEnabled = false
        navigationItem.rightBarButtonItem?.isEnabled = false
        result.text = "正在转写…"
        Task {
            defer {
                processing = false
                transcribeButton?.isEnabled = true
                navigationItem.rightBarButtonItem?.isEnabled = true
            }
            do {
                let transcript = try await RecordingIntelligence.timedTranscript(url, locale: locale)
                try JSONEncoder().encode(transcript).write(to: transcriptURL, options: .atomic)
                showTranscript(transcript)
                result.text = nil
            } catch {
                result.text = error.localizedDescription
            }
        }
    }

    private func showTranscript(_ transcript: RecordingTranscript?) {
        let text = transcript?.text
        let hasText = text?.isEmpty == false
        transcriptLabel.text = text
        transcriptLabel.isHidden = !hasText
        copyButton?.isHidden = !hasText
        copyButton?.setTitle("复制全文", for: .normal)
    }

    private func copyTranscript() {
        guard let text = transcriptLabel.text, !text.isEmpty else { return }
        UIPasteboard.general.string = text
        copyButton?.setTitle("已复制全文", for: .normal)
        UINotificationFeedbackGenerator().notificationOccurred(.success)
        UIAccessibility.post(notification: .announcement, argument: "已复制全文")
    }

    private func shareRecording() {
        let sheet = UIActivityViewController(activityItems: [url], applicationActivities: nil)
        sheet.popoverPresentationController?.sourceView = shareButton
        if let shareButton { sheet.popoverPresentationController?.sourceRect = shareButton.bounds }
        present(sheet, animated: true)
    }

    @objc private func confirmDeletion() {
        guard !processing else { return }
        let alert = UIAlertController(title: "删除录音？",
                                      message: "这将删除 iPhone 上的录音和对应的文字稿。开发板上的录音会保留。",
                                      preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "取消", style: .cancel))
        alert.addAction(UIAlertAction(title: "删除", style: .destructive) { [weak self] _ in
            self?.deleteRecording()
        })
        present(alert, animated: true)
    }

    private func deleteRecording() {
        playback.stop()
        do {
            try RecordingImport.removeSavedRecording(url)
            onDelete()
            navigationController?.popViewController(animated: true)
        } catch {
            result.text = "无法删除录音：\(error.localizedDescription)"
        }
    }
}
