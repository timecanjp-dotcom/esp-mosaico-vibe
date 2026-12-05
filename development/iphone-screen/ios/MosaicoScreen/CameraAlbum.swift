import ImageIO
import Photos
import UIKit

private struct BoardPhoto {
    let data: Data
    let filename: String

    static func authorizeSaving() async -> Bool {
        let access = await PHPhotoLibrary.requestAuthorization(for: .addOnly)
        return access == .authorized || access == .limited
    }

    func save() async throws {
        try await PHPhotoLibrary.shared().performChanges {
            let options = PHAssetResourceCreationOptions()
            options.originalFilename = filename
            PHAssetCreationRequest.forAsset().addResource(with: .photo, data: data, options: options)
        }
    }
}

private final class CameraAlbumClient: NSObject, URLSessionTaskDelegate {
    struct Session: Decodable { let protocolVersion: Int; let path: String
        enum CodingKeys: String, CodingKey { case protocolVersion = "protocol", path }
    }
    struct Page: Decodable { let ids: [UInt32]; let next: UInt32 }
    private lazy var session: URLSession = {
        let config = URLSessionConfiguration.ephemeral
        config.allowsCellularAccess = false
        config.timeoutIntervalForRequest = 5
        config.timeoutIntervalForResource = 10
        config.httpMaximumConnectionsPerHost = 1
        return URLSession(configuration: config)
    }()

    func request(_ path: String, type: String, max: Int) async throws -> (Data, HTTPURLResponse) {
        let url = BoardHotspot.residentURL.appending(path: path)
        let (bytes, response) = try await session.bytes(for: URLRequest(url: url), delegate: self)
        guard let http = response as? HTTPURLResponse, http.statusCode == 200,
              http.mimeType == type, http.expectedContentLength <= Int64(max) else {
            throw URLError(.badServerResponse)
        }
        var data = Data()
        for try await byte in bytes {
            guard data.count < max else { throw URLError(.dataLengthExceedsMaximum) }
            data.append(byte)
        }
        return (data, http)
    }

    func open() async throws -> String {
        let value = try JSONDecoder().decode(Session.self,
            from: await request("photos/session", type: "application/json", max: 256).0)
        guard value.protocolVersion == 1,
              value.path.range(of: #"\A/s/[a-f0-9]{32}/\z"#, options: .regularExpression) != nil else {
            throw URLError(.badServerResponse)
        }
        return String(value.path.dropFirst())
    }

    func page(_ base: String, before: UInt32) async throws -> Page {
        let tail = before == 0 ? "list" : "list/\(before)"
        let page = try JSONDecoder().decode(Page.self,
            from: await request(base + tail, type: "application/json", max: 768).0)
        guard page.ids.count <= 24, page.ids.allSatisfy({ $0 > 0 && (before == 0 || $0 < before) }),
              zip(page.ids, page.ids.dropFirst()).allSatisfy({ $0.0 > $0.1 }),
              page.next == 0 || (page.ids.count == 24 && page.next == page.ids.last) else {
            throw URLError(.badServerResponse)
        }
        return page
    }

    static func name(_ id: UInt32) -> String { String(format: "IMG_%08u.jpg", id) }

    func jpeg(_ base: String, id: UInt32) async throws -> Data {
        try await namedJPEG(base, id: id).data
    }

    func namedJPEG(_ base: String, id: UInt32) async throws -> BoardPhoto {
        let (data, response) = try await request(base + "download/" + Self.name(id), type: "image/jpeg", max: 262144)
        guard data.count >= 4, data.prefix(2).elementsEqual([0xff, 0xd8]),
              data.suffix(2).elementsEqual([0xff, 0xd9]) else { throw URLError(.cannotDecodeContentData) }
        let name = response.suggestedFilename
        let dated = name?.range(of: #"\A[0-9]{4}(?:-[0-9]{2}){5}(?:-[0-9]{2})?\.jpg\z"#,
                               options: .regularExpression) != nil
        return BoardPhoto(data: data, filename: dated ? name ?? Self.name(id) : Self.name(id))
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                    newRequest request: URLRequest, completionHandler: @escaping (URLRequest?) -> Void) {
        completionHandler(nil)
    }
}

final class CameraAlbumController: UIViewController, UICollectionViewDataSource, UICollectionViewDelegateFlowLayout {
    private let client = CameraAlbumClient()
    private let thumbs = NSCache<NSNumber, UIImage>()
    private let grid = UICollectionView(frame: .zero, collectionViewLayout: UICollectionViewFlowLayout())
    private let message = UILabel()
    private let save = UIButton(type: .system)
    private let retry = UIButton(type: .system)
    private let join = Graphite.button("连接开发板热点")
    private let captureButton = Graphite.button("让开发板拍照", primary: true)
    private lazy var selectionItem = UIBarButtonItem(title: "多选", style: .plain,
                                                      target: self, action: #selector(toggleSelection))
    private let connection = UILabel()
    private var base = ""
    private var ids: [UInt32] = []
    private var selection = Set<UInt32>()
    private var selecting = false
    private var nextCursor: UInt32 = 0
    private var loading = false
    private var saving = false
    private var pageFailed = false
    private var observer: NSObjectProtocol?

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = ScreenTheme.background
        navigationItem.backButtonDisplayMode = .minimal
        navigationItem.rightBarButtonItems = [
            selectionItem,
            UIBarButtonItem(title: "二维码", style: .plain, target: self, action: #selector(openQR)),
        ]
        let heading = UILabel()
        heading.text = "开发板照片"
        heading.font = .preferredFont(forTextStyle: .largeTitle)
        heading.adjustsFontForContentSizeCategory = true
        heading.textColor = ScreenTheme.foreground
        heading.numberOfLines = 0
        heading.accessibilityTraits.insert(.header)
        connection.text = "● 开发板已连接"
        connection.font = .preferredFont(forTextStyle: .subheadline)
        connection.adjustsFontForContentSizeCategory = true
        connection.textColor = ScreenTheme.ready
        connection.numberOfLines = 0
        connection.isHidden = true
        captureButton.addTarget(self, action: #selector(capture), for: .touchUpInside)
        message.numberOfLines = 0
        message.font = .preferredFont(forTextStyle: .footnote)
        message.adjustsFontForContentSizeCategory = true
        message.textColor = ScreenTheme.secondary
        if let layout = grid.collectionViewLayout as? UICollectionViewFlowLayout {
            layout.minimumInteritemSpacing = 8
            layout.minimumLineSpacing = 8
        }
        grid.backgroundColor = ScreenTheme.background
        grid.register(CameraAlbumCell.self, forCellWithReuseIdentifier: "photo")
        grid.dataSource = self; grid.delegate = self
        grid.accessibilityLabel = "板端照片缩略图"
        thumbs.countLimit = 96

        save.configuration = Graphite.configuration("下载原图", primary: true)
        save.heightAnchor.constraint(greaterThanOrEqualToConstant: 48).isActive = true
        save.addAction(UIAction { [weak self] _ in self?.download() }, for: .touchUpInside)
        retry.configuration = Graphite.configuration("刷新")
        retry.configuration?.baseForegroundColor = ScreenTheme.accent
        retry.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
        retry.addAction(UIAction { [weak self] _ in
            guard let self else { return }
            self.load(reset: !self.pageFailed)
        }, for: .touchUpInside)
        join.addAction(UIAction { [weak self] _ in self?.load(reset: true, joinHotspot: true) }, for: .touchUpInside)

        let header = UIStackView(arrangedSubviews: [message, retry])
        header.alignment = .center; header.spacing = 12
        retry.setContentCompressionResistancePriority(.required, for: .horizontal)
        retry.setContentHuggingPriority(.required, for: .horizontal)
        let stack = UIStackView(arrangedSubviews: [heading, connection, captureButton, header, join, grid, save])
        stack.axis = .vertical; stack.spacing = 14
        stack.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(stack)
        let safe = view.safeAreaLayoutGuide
        NSLayoutConstraint.activate([
            stack.topAnchor.constraint(equalTo: safe.topAnchor, constant: 16),
            stack.leadingAnchor.constraint(equalTo: safe.leadingAnchor, constant: 24),
            stack.trailingAnchor.constraint(equalTo: safe.trailingAnchor, constant: -24),
            stack.bottomAnchor.constraint(equalTo: safe.bottomAnchor, constant: -12),
        ])
        observer = NotificationCenter.default.addObserver(forName: UIApplication.didBecomeActiveNotification,
            object: nil, queue: .main) { [weak self] _ in
            guard let self, self.base.isEmpty, self.viewIfLoaded?.window != nil else { return }
            self.load(reset: true)
        }
        load(reset: true)
    }

    deinit {
        if let observer { NotificationCenter.default.removeObserver(observer) }
    }

    override func viewWillAppear(_ animated: Bool) {
        super.viewWillAppear(animated)
        grid.reloadData()
    }

    @objc private func openQR() {
        navigationController?.pushViewController(CameraPhotoController(), animated: true)
    }

    @objc private func capture() {
        guard captureButton.isEnabled, !saving else { return }
        captureButton.isEnabled = false
        Task {
            defer { captureButton.isEnabled = true }
            do {
                try await BoardHotspot.perform("photo")
                load(reset: true)
            } catch {
                message.text = error.localizedDescription
            }
        }
    }

    @objc private func toggleSelection() {
        guard !saving else { return }
        selecting.toggle()
        selection.removeAll()
        grid.reloadData()
        updateControls()
    }

    private func updateControls() {
        retry.isEnabled = !loading && !saving
        join.isEnabled = !loading && !saving
        join.isHidden = !base.isEmpty
        connection.isHidden = base.isEmpty
        selectionItem.title = selecting ? "取消多选" : "多选"
        save.isHidden = !selecting
        save.isEnabled = !selection.isEmpty && !saving && !loading
        save.configuration?.title = selection.isEmpty ? "下载原图" : "下载原图（\(selection.count)）"
    }

    private func load(reset: Bool, joinHotspot: Bool = false) {
        guard !loading, !saving, reset || nextCursor != 0 else { return }
        loading = true; pageFailed = false
        if reset {
            base = ""; ids = []; selection.removeAll(); nextCursor = 0
            thumbs.removeAllObjects()
            grid.reloadData()
            grid.setContentOffset(.zero, animated: false)
        }
        message.text = !joinHotspot ? "正在读取开发板照片…" : "请在系统弹窗中确认加入 Wi-Fi…"
        updateControls()
        Task {
            defer { loading = false; updateControls() }
            do {
                let path: String
                if joinHotspot {
                    try await BoardWiFi.shared.joinScreenHotspot()
                    message.text = "正在读取开发板照片…"
                    path = try await BoardWiFi.shared.afterJoining { try await client.open() }
                } else {
                    path = reset ? try await client.open() : base
                }
                let page = try await client.page(path, before: nextCursor)
                base = path; nextCursor = page.next
                let start = ids.count
                ids.append(contentsOf: page.ids)
                grid.insertItems(at: (start..<ids.count).map { IndexPath(item: $0, section: 0) })
                message.text = ids.isEmpty ? "开发板上暂无照片。" : "点照片看大图，或使用「多选」批量下载。"
            } catch let error as BoardWiFi.JoinError {
                message.text = error.localizedDescription
            } catch {
                pageFailed = !reset
                message.text = reset
                    ? "连接 Mosaico-Screen 后刷新开发板照片。"
                    : "更多照片加载失败，请刷新重试。"
            }
        }
    }

    private func download() {
        let items = ids.filter(selection.contains)
        guard !items.isEmpty, !saving, !loading else { return }
        saving = true
        updateControls()
        Task {
            defer { saving = false; updateControls() }
            guard await BoardPhoto.authorizeSaving() else {
                message.text = "请在系统设置中允许 \(AppIdentity.displayName) 添加照片。"
                return
            }
            var saved = 0
            for id in items {
                message.text = "正在保存 \(saved + 1)/\(items.count)…"
                do {
                    let photo = try await client.namedJPEG(base, id: id)
                    try await photo.save()
                    saved += 1; selection.remove(id)
                } catch { break }
            }
            grid.reloadData()
            message.text = saved == items.count
                ? "已保存 \(saved) 张原图到相册。"
                : "已保存 \(saved) 张。剩余照片仍选中，可以重试。"
        }
    }

    func collectionView(_ collectionView: UICollectionView, numberOfItemsInSection section: Int) -> Int { ids.count }

    func collectionView(_ collectionView: UICollectionView, cellForItemAt indexPath: IndexPath) -> UICollectionViewCell {
        let cell = collectionView.dequeueReusableCell(withReuseIdentifier: "photo", for: indexPath) as! CameraAlbumCell
        let id = ids[indexPath.item]
        cell.update(id: id, checked: selection.contains(id), selecting: selecting)
        let key = NSNumber(value: id)
        if let cached = thumbs.object(forKey: key) { cell.image.image = cached }
        else {
            let path = base
            cell.work = Task { [weak self, weak cell] in
                guard let self, let data = try? await self.client.jpeg(path, id: id),
                      !Task.isCancelled, self.base == path,
                      let source = CGImageSourceCreateWithData(data as CFData, nil),
                      let thumb = CGImageSourceCreateThumbnailAtIndex(source, 0, [
                        kCGImageSourceCreateThumbnailFromImageAlways: true,
                        kCGImageSourceCreateThumbnailWithTransform: true,
                        kCGImageSourceThumbnailMaxPixelSize: 160,
                      ] as CFDictionary) else { return }
                let image = UIImage(cgImage: thumb)
                self.thumbs.setObject(image, forKey: key)
                cell?.image.image = image
            }
        }
        return cell
    }

    func collectionView(_ collectionView: UICollectionView, didSelectItemAt indexPath: IndexPath) {
        guard !saving else { return }
        let id = ids[indexPath.item]
        guard selecting else { showPhoto(id); return }
        if !selection.insert(id).inserted { selection.remove(id) }
        (collectionView.cellForItem(at: indexPath) as? CameraAlbumCell)?.update(id: id, checked: selection.contains(id), selecting: true)
        updateControls()
    }

    private func showPhoto(_ id: UInt32) {
        guard !base.isEmpty, let index = ids.firstIndex(of: id) else { return }
        for case let cell as CameraAlbumCell in grid.visibleCells { cell.work?.cancel() }
        let preview = BoardPhotoPager(client: client, path: base, ids: ids, index: index, next: nextCursor)
        navigationController?.pushViewController(preview, animated: true)
    }

    func collectionView(_ collectionView: UICollectionView, willDisplay cell: UICollectionViewCell,
                        forItemAt indexPath: IndexPath) {
        if indexPath.item >= ids.count - 3 && !pageFailed { load(reset: false) }
    }

    func collectionView(_ collectionView: UICollectionView, didEndDisplaying cell: UICollectionViewCell,
                        forItemAt indexPath: IndexPath) {
        (cell as? CameraAlbumCell)?.work?.cancel()
    }

    func collectionView(_ collectionView: UICollectionView, layout: UICollectionViewLayout,
                        sizeForItemAt indexPath: IndexPath) -> CGSize {
        let width = max(1, floor((collectionView.bounds.width - 8) / 2))
        return CGSize(width: width, height: floor(width * 0.78))
    }
}

private final class BoardPhotoPager: UIPageViewController, UIPageViewControllerDataSource, UIPageViewControllerDelegate {
    private let client: CameraAlbumClient
    private let path: String
    private var ids: [UInt32]
    private let initialIndex: Int
    private var nextCursor: UInt32
    private var loading = false
    private var transitioning = false
    private var refreshNavigation = false
    private lazy var save = UIBarButtonItem(image: UIImage(systemName: "arrow.down.to.line"),
                                            style: .plain, target: self, action: #selector(saveCurrent))

    init(client: CameraAlbumClient, path: String, ids: [UInt32], index: Int, next: UInt32) {
        self.client = client
        self.path = path
        self.ids = ids
        self.initialIndex = index
        self.nextCursor = next
        super.init(transitionStyle: .scroll, navigationOrientation: .horizontal)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = .black
        dataSource = self
        delegate = self
        save.accessibilityLabel = "下载原图"
        navigationItem.rightBarButtonItem = save
        setViewControllers([page(initialIndex)], direction: .forward, animated: false)
        updatePage()
    }

    private func page(_ index: Int) -> BoardPhotoPage {
        BoardPhotoPage(index: index, id: ids[index], client: client, path: path)
    }

    func pageViewController(_ pageViewController: UIPageViewController,
                            viewControllerBefore viewController: UIViewController) -> UIViewController? {
        guard let current = viewController as? BoardPhotoPage, current.index > 0 else { return nil }
        return page(current.index - 1)
    }

    func pageViewController(_ pageViewController: UIPageViewController,
                            viewControllerAfter viewController: UIViewController) -> UIViewController? {
        guard let current = viewController as? BoardPhotoPage, current.index + 1 < ids.count else { return nil }
        return page(current.index + 1)
    }

    func pageViewController(_ pageViewController: UIPageViewController,
                            willTransitionTo pendingViewControllers: [UIViewController]) {
        transitioning = true
    }

    func pageViewController(_ pageViewController: UIPageViewController, didFinishAnimating finished: Bool,
                            previousViewControllers: [UIViewController], transitionCompleted completed: Bool) {
        transitioning = false
        updatePage()
    }

    private func updatePage() {
        guard let current = viewControllers?.first as? BoardPhotoPage else { return }
        title = CameraAlbumClient.name(current.id)
        if refreshNavigation {
            refreshNavigation = false
            setViewControllers([current], direction: .forward, animated: false)
        }
        guard nextCursor != 0, current.index >= ids.count - 3, !loading else { return }
        loading = true
        Task {
            defer { loading = false }
            guard let more = try? await client.page(path, before: nextCursor) else { return }
            ids.append(contentsOf: more.ids)
            nextCursor = more.next
            refreshNavigation = true
            if !transitioning, let current = viewControllers?.first as? BoardPhotoPage {
                refreshNavigation = false
                setViewControllers([current], direction: .forward, animated: false)
            }
        }
    }

    @objc private func saveCurrent() {
        guard let current = viewControllers?.first as? BoardPhotoPage else { return }
        save.isEnabled = false
        Task {
            defer { save.isEnabled = true }
            var result: String
            if await BoardPhoto.authorizeSaving() {
                do {
                    let photo: BoardPhoto
                    if let loaded = current.photo { photo = loaded }
                    else { photo = try await client.namedJPEG(path, id: current.id) }
                    try await photo.save()
                    result = "原图已保存到 iPhone 相册。"
                } catch { result = "保存失败，请确认热点连接后重试。" }
            } else {
                result = "请在系统设置中允许 \(AppIdentity.displayName) 添加照片。"
            }
            guard navigationController?.topViewController === self else { return }
            let alert = UIAlertController(title: "下载原图", message: result, preferredStyle: .alert)
            alert.addAction(UIAlertAction(title: "好", style: .default))
            present(alert, animated: true)
        }
    }
}

private final class BoardPhotoPage: UIViewController {
    let index: Int
    let id: UInt32
    private let client: CameraAlbumClient
    private let path: String
    private let image = UIImageView()
    private let spinner = UIActivityIndicatorView(style: .large)
    private let retry = Graphite.button("原图加载失败，重试")
    private var work: Task<Void, Never>?
    private(set) var photo: BoardPhoto?

    init(index: Int, id: UInt32, client: CameraAlbumClient, path: String) {
        self.index = index
        self.id = id
        self.client = client
        self.path = path
        super.init(nibName: nil, bundle: nil)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }
    deinit { work?.cancel() }

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = .black
        image.contentMode = .scaleAspectFit
        image.isAccessibilityElement = true
        image.accessibilityLabel = CameraAlbumClient.name(id)
        spinner.color = ScreenTheme.foreground
        retry.addAction(UIAction { [weak self] _ in self?.load() }, for: .touchUpInside)
        for element in [image, spinner, retry] as [UIView] {
            element.translatesAutoresizingMaskIntoConstraints = false
            view.addSubview(element)
        }
        let bounds = view.safeAreaLayoutGuide
        NSLayoutConstraint.activate([
            image.topAnchor.constraint(equalTo: bounds.topAnchor),
            image.bottomAnchor.constraint(equalTo: bounds.bottomAnchor),
            image.leadingAnchor.constraint(equalTo: bounds.leadingAnchor),
            image.trailingAnchor.constraint(equalTo: bounds.trailingAnchor),
            spinner.centerXAnchor.constraint(equalTo: bounds.centerXAnchor),
            spinner.centerYAnchor.constraint(equalTo: bounds.centerYAnchor),
            retry.centerXAnchor.constraint(equalTo: bounds.centerXAnchor),
            retry.centerYAnchor.constraint(equalTo: bounds.centerYAnchor),
            retry.widthAnchor.constraint(lessThanOrEqualTo: bounds.widthAnchor, constant: -32),
        ])
        load()
    }

    private func load() {
        retry.isHidden = true
        spinner.startAnimating()
        work = Task { [weak self, client, path, id] in
            let item = try? await client.namedJPEG(path, id: id)
            guard let self, !Task.isCancelled else { return }
            spinner.stopAnimating()
            if let item, let decoded = UIImage(data: item.data) {
                photo = item
                image.image = decoded
            } else { retry.isHidden = false }
        }
    }
}

private final class CameraAlbumCell: UICollectionViewCell {
    let image = UIImageView()
    var work: Task<Void, Never>?
    private let mark = UIImageView()

    override init(frame: CGRect) {
        super.init(frame: frame)
        isAccessibilityElement = true
        contentView.backgroundColor = ScreenTheme.surface
        contentView.layer.cornerRadius = 14; contentView.clipsToBounds = true
        image.contentMode = .scaleAspectFill
        image.translatesAutoresizingMaskIntoConstraints = false
        mark.translatesAutoresizingMaskIntoConstraints = false
        mark.backgroundColor = ScreenTheme.background
        mark.layer.cornerRadius = 12
        contentView.addSubview(image); contentView.addSubview(mark)
        NSLayoutConstraint.activate([
            image.topAnchor.constraint(equalTo: contentView.topAnchor),
            image.bottomAnchor.constraint(equalTo: contentView.bottomAnchor),
            image.leadingAnchor.constraint(equalTo: contentView.leadingAnchor),
            image.trailingAnchor.constraint(equalTo: contentView.trailingAnchor),
            mark.topAnchor.constraint(equalTo: contentView.topAnchor, constant: 5),
            mark.trailingAnchor.constraint(equalTo: contentView.trailingAnchor, constant: -5),
            mark.widthAnchor.constraint(equalToConstant: 24),
            mark.heightAnchor.constraint(equalToConstant: 24),
        ])
    }

    required init?(coder: NSCoder) { return nil }

    override func prepareForReuse() {
        super.prepareForReuse()
        work?.cancel(); work = nil; image.image = nil
    }

    func update(id: UInt32, checked: Bool, selecting: Bool) {
        mark.isHidden = !selecting
        mark.image = UIImage(systemName: checked ? "checkmark.circle.fill" : "circle")
        mark.tintColor = checked ? ScreenTheme.accent : ScreenTheme.foreground
        accessibilityLabel = CameraAlbumClient.name(id)
        accessibilityHint = selecting ? "切换选中状态" : "查看大图"
        accessibilityTraits = checked ? [.button, .selected] : .button
    }
}
