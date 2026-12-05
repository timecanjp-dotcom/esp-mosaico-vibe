import UIKit
import ReplayKit
import AVFoundation
import AccessorySetupKit
import CoreBluetooth
import os

@main
final class AppDelegate: UIResponder, UIApplicationDelegate {
    func application(_ application: UIApplication,
                     configurationForConnecting connectingSceneSession: UISceneSession,
                     options: UIScene.ConnectionOptions) -> UISceneConfiguration {
        let config = UISceneConfiguration(name: "Default Configuration",
                                          sessionRole: connectingSceneSession.role)
        config.delegateClass = SceneDelegate.self
        return config
    }
}

final class SceneDelegate: UIResponder, UIWindowSceneDelegate {
    var window: UIWindow?

    func scene(_ scene: UIScene, willConnectTo session: UISceneSession,
               options connectionOptions: UIScene.ConnectionOptions) {
        guard let windowScene = scene as? UIWindowScene else { return }
        let window = UIWindow(windowScene: windowScene)
        let navigation = UINavigationController(rootViewController: ModuleCatalogController())
        navigation.overrideUserInterfaceStyle = .dark
        window.rootViewController = navigation
        window.makeKeyAndVisible()
        self.window = window
    }
}

final class BoardConnection: NSObject {
    var connected = false
    var hotspotReachable = false
    var checking = false
    private(set) var hasChecked = false
    var info: DeviceInfo?
    var fps: Double?
    var changed: (() -> Void)?
    private let session = ScreenConfig.session()
    private var checkTask: Task<Void, Never>?
    private var foregroundObserver: NSObjectProtocol?
    private var timer: Timer?
    private var previous: Int?
    private var previousTime: TimeInterval = 0
    deinit {
        timer?.invalidate()
        checkTask?.cancel()
        if let foregroundObserver { NotificationCenter.default.removeObserver(foregroundObserver) }
        session.invalidateAndCancel()
    }
    func start() {
        guard timer == nil else { return }
        foregroundObserver = NotificationCenter.default.addObserver(
            forName: UIApplication.didBecomeActiveNotification, object: nil, queue: .main
        ) { [weak self] _ in self?.check() }
        timer = Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { [weak self] _ in
            guard UIApplication.shared.applicationState == .active else { return }
            self?.check()
        }
    }
    @discardableResult
    func check(restart: Bool = false) -> Task<Void, Never> {
        if let checkTask {
            if !restart { return checkTask }
            checkTask.cancel()
        }
        checking = true
        let task = Task { @MainActor [weak self, session] in
            let info = await Self.probeMirror(session)
            guard !Task.isCancelled else { return }
            let reachable = info != nil ? true : await Self.probeHotspot(session)
            guard !Task.isCancelled else { return }
            self?.finishCheck(info: info, reachable: reachable)
        }
        checkTask = task
        if restart { changed?() }
        return task
    }

    private static func probeMirror(_ session: URLSession) async -> DeviceInfo? {
        guard let (data, response) = try? await session.data(from: BoardHotspot.baseURL.appendingPathComponent("info")),
              ScreenConfig.validate(data, response: response) else { return nil }
        return try? JSONDecoder().decode(DeviceInfo.self, from: data)
    }

    private static func probeHotspot(_ session: URLSession) async -> Bool {
        guard let (data, response) = try? await session.data(from: BoardHotspot.residentURL.appendingPathComponent("photos/session")),
              (response as? HTTPURLResponse)?.statusCode == 200,
              let metadata = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] else { return false }
        return metadata["protocol"] as? Int == 1 && metadata["path"] is String
    }

    @MainActor
    private func finishCheck(info: DeviceInfo?, reachable: Bool) {
        checkTask = nil
        checking = false
        hasChecked = true
        connected = info != nil
        hotspotReachable = reachable
        self.info = info
        let now = ProcessInfo.processInfo.systemUptime
        if let count = info?.displayed {
            if let old = previous, count >= old, now > previousTime {
                fps = Double(count - old) / (now - previousTime)
            } else { fps = nil }
            previous = count
            previousTime = now
        } else { previous = nil; fps = nil }
        changed?()
    }
}

enum ScreenTheme {
    static let background = color(0x131617)
    static let foreground = color(0xF5F3ED)
    static let secondary = color(0xADB6B5)
    static let separator = color(0x343B3C)
    static let surface = color(0x1C2021)
    static let control = color(0x252A2B)
    static let accent = color(0xF3B66F)
    static let accentSurface = color(0x33291E)
    static let onAccent = color(0x25190D)
    static let ready = color(0xA9D2AC)

    private static func color(_ value: UInt32) -> UIColor {
        UIColor(red: CGFloat((value >> 16) & 255) / 255,
                green: CGFloat((value >> 8) & 255) / 255,
                blue: CGFloat(value & 255) / 255, alpha: 1)
    }
}

@MainActor
enum Graphite {
    static func panel(_ views: [UIView], spacing: CGFloat = 12) -> UIStackView {
        let stack = UIStackView(arrangedSubviews: views)
        stack.axis = .vertical
        stack.spacing = spacing
        stack.isLayoutMarginsRelativeArrangement = true
        stack.directionalLayoutMargins = .init(top: 16, leading: 16, bottom: 16, trailing: 16)
        stack.backgroundColor = ScreenTheme.surface
        stack.layer.cornerRadius = 22
        stack.layer.borderWidth = 1
        stack.layer.borderColor = ScreenTheme.separator.cgColor
        return stack
    }

    static func divider() -> UIView {
        let line = UIView()
        line.backgroundColor = ScreenTheme.separator
        line.heightAnchor.constraint(equalToConstant: 1 / 2.0).isActive = true
        line.isAccessibilityElement = false
        return line
    }

    static func configuration(_ title: String, symbol: String? = nil,
                              primary: Bool = false) -> UIButton.Configuration {
        var configuration = UIButton.Configuration.filled()
        configuration.title = title
        configuration.image = symbol.flatMap { UIImage(systemName: $0) }
        configuration.imagePadding = 8
        configuration.baseBackgroundColor = primary ? ScreenTheme.accent : ScreenTheme.control
        configuration.baseForegroundColor = primary ? ScreenTheme.onAccent : ScreenTheme.foreground
        configuration.cornerStyle = .fixed
        configuration.background.cornerRadius = 14
        configuration.contentInsets = .init(top: 10, leading: 12, bottom: 10, trailing: 12)
        configuration.titleLineBreakMode = .byWordWrapping
        configuration.titleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { value in
            var value = value
            value.font = .preferredFont(forTextStyle: primary ? .headline : .subheadline)
            return value
        }
        return configuration
    }

    static func button(_ title: String, symbol: String? = nil, primary: Bool = false,
                       handler: (() -> Void)? = nil) -> UIButton {
        let button = UIButton(configuration: configuration(title, symbol: symbol, primary: primary))
        button.titleLabel?.adjustsFontForContentSizeCategory = true
        button.heightAnchor.constraint(greaterThanOrEqualToConstant: primary ? 52 : 44).isActive = true
        if let handler { button.addAction(UIAction { _ in handler() }, for: .touchUpInside) }
        return button
    }

    static func link(_ title: String, subtitle: String? = nil, symbol: String? = nil,
                     handler: @escaping () -> Void) -> UIButton {
        var configuration = configuration(title, symbol: symbol)
        configuration.subtitle = subtitle
        configuration.baseBackgroundColor = ScreenTheme.surface
        configuration.background.strokeColor = ScreenTheme.separator
        configuration.background.strokeWidth = 1
        configuration.titleAlignment = .leading
        configuration.contentInsets = .init(top: 14, leading: 16, bottom: 14, trailing: 38)
        configuration.subtitleLineBreakMode = .byWordWrapping
        configuration.imageColorTransformer = UIConfigurationColorTransformer { _ in ScreenTheme.accent }
        configuration.subtitleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { attributes in
            var attributes = attributes
            attributes.foregroundColor = ScreenTheme.secondary
            attributes.font = .preferredFont(forTextStyle: .footnote)
            return attributes
        }
        let button = UIButton(configuration: configuration)
        button.contentHorizontalAlignment = .leading
        button.titleLabel?.adjustsFontForContentSizeCategory = true
        button.subtitleLabel?.adjustsFontForContentSizeCategory = true
        button.heightAnchor.constraint(greaterThanOrEqualToConstant: subtitle == nil ? 50 : 72).isActive = true
        let arrow = UIImageView(image: UIImage(systemName: "chevron.right"))
        arrow.tintColor = ScreenTheme.secondary
        arrow.translatesAutoresizingMaskIntoConstraints = false
        button.addSubview(arrow)
        NSLayoutConstraint.activate([
            arrow.trailingAnchor.constraint(equalTo: button.trailingAnchor, constant: -16),
            arrow.centerYAnchor.constraint(equalTo: button.centerYAnchor),
        ])
        button.addAction(UIAction { _ in handler() }, for: .touchUpInside)
        return button
    }

    static func badge(_ symbol: String) -> UIView {
        let badge = UIView()
        badge.backgroundColor = ScreenTheme.accentSurface
        badge.layer.cornerRadius = 13
        let icon = UIImageView(image: UIImage(systemName: symbol,
            withConfiguration: UIImage.SymbolConfiguration(pointSize: 24, weight: .regular)))
        icon.tintColor = ScreenTheme.accent
        icon.contentMode = .scaleAspectFit
        icon.translatesAutoresizingMaskIntoConstraints = false
        badge.addSubview(icon)
        NSLayoutConstraint.activate([
            badge.widthAnchor.constraint(equalToConstant: 50),
            badge.heightAnchor.constraint(equalToConstant: 50),
            icon.centerXAnchor.constraint(equalTo: badge.centerXAnchor),
            icon.centerYAnchor.constraint(equalTo: badge.centerYAnchor),
            icon.widthAnchor.constraint(equalToConstant: 30),
            icon.heightAnchor.constraint(equalToConstant: 30),
        ])
        badge.accessibilityElementsHidden = true
        return badge
    }
}

final class ModuleCatalogController: PlainPage {
    private let board = BoardConnection()
    private let recordings = BoardRecordingsController()
    private lazy var screen = ScreenViewController(board: board)
    private lazy var tools = ToolsController(board: board)
    private var wifiButton: UIButton?
    private var wifiStatus: UILabel?
    private var networkDescription: UILabel?
    private let moduleGrid = UIStackView()
    private var modules: [UIButton] = []
    private var openedShutterForTest = false
    private var joiningWiFi = false

    override func viewDidLoad() {
        super.viewDidLoad()
        let title = text(AppIdentity.displayName, .largeTitle)
        title.accessibilityTraits.insert(.header)
        title.font = UIFontMetrics(forTextStyle: .largeTitle).scaledFont(for: .systemFont(ofSize: 43))
        let about = Graphite.button(NSLocalizedString("about.title", comment: ""), symbol: "info.circle") { [weak self] in
            self?.navigationController?.pushViewController(AboutController(), animated: true)
        }
        about.accessibilityIdentifier = "about"
        about.setContentHuggingPriority(.required, for: .horizontal)
        about.setContentCompressionResistancePriority(.required, for: .horizontal)
        let headingRow = UIStackView(arrangedSubviews: [title, about])
        headingRow.alignment = .center
        headingRow.spacing = 12
        stack.addArrangedSubview(headingRow)
        let requirement = text(NSLocalizedString("home.board_requirement", comment: ""), .subheadline, muted: true)
        stack.addArrangedSubview(requirement)
        stack.setCustomSpacing(24, after: requirement)
        let deviceStatus = text("", .subheadline)
        wifiStatus = deviceStatus
        let deviceName = text(BoardHotspot.ssid, .title3)
        let labels = UIStackView(arrangedSubviews: [deviceName, deviceStatus])
        labels.axis = .vertical
        labels.spacing = 4
        let identity = UIStackView(arrangedSubviews: [Graphite.badge("wifi"), labels])
        identity.spacing = 12
        identity.alignment = .center
        let network = text("当前网络：开发板 Wi-Fi", .subheadline, muted: true)
        networkDescription = network
        let connect = Graphite.button("连接开发板 Wi-Fi", primary: true) { [weak self] in
            self?.connectWiFi()
        }
        wifiButton = connect
        let networkAction = UIView()
        for item in [network, connect] {
            networkAction.addSubview(item)
            item.translatesAutoresizingMaskIntoConstraints = false
            NSLayoutConstraint.activate([
                item.leadingAnchor.constraint(equalTo: networkAction.leadingAnchor),
                item.trailingAnchor.constraint(equalTo: networkAction.trailingAnchor),
                item.centerYAnchor.constraint(equalTo: networkAction.centerYAnchor),
                item.topAnchor.constraint(greaterThanOrEqualTo: networkAction.topAnchor),
                item.bottomAnchor.constraint(lessThanOrEqualTo: networkAction.bottomAnchor),
            ])
        }
        networkAction.heightAnchor.constraint(greaterThanOrEqualToConstant: 52).isActive = true
        let device = Graphite.panel([identity, Graphite.divider(), networkAction])
        stack.addArrangedSubview(device)
        stack.setCustomSpacing(28, after: device)
        refreshWiFi()
        navigationItem.backButtonDisplayMode = .minimal
        screen.openTools = { [weak self] in
            guard let self else { return }
            self.navigationController?.pushViewController(self.tools, animated: true)
        }
        board.changed = { [weak self] in
            self?.refreshWiFi()
            self?.screen.refresh()
            self?.tools.refresh()
        }
        if BoardWiFi.shared.hasPairedBoard { board.start() }
        section("设备工具")
        moduleGrid.axis = .vertical
        moduleGrid.spacing = 14
        stack.addArrangedSubview(moduleGrid)
        modules = [
            module("投屏", subtitle: "共享 iPhone 画面", symbol: "display") { [weak self] in
                guard let self else { return }
                navigationController?.pushViewController(screen, animated: true)
            },
            module("录音", subtitle: "导入录音并转写", symbol: "mic") { [weak self] in
                guard let self else { return }
                navigationController?.pushViewController(recordings, animated: true)
            },
            module("相机", subtitle: "遥控拍照、浏览原图", symbol: "camera") { [weak self] in
                self?.navigationController?.pushViewController(CameraAlbumController(), animated: true)
            },
            module("收音机", subtitle: "管理在线电台", symbol: "antenna.radiowaves.left.and.right") { [weak self] in
                self?.navigationController?.pushViewController(RadioStationsController(), animated: true)
            },
        ]
        layoutModules()
        registerForTraitChanges([UITraitPreferredContentSizeCategory.self]) {
            (self: Self, _) in self.layoutModules()
        }
    }

    private func module(_ title: String, subtitle: String, symbol: String,
                        handler: @escaping () -> Void) -> UIButton {
        let button = UIButton(type: .system)
        let name = text(title, .title3)
        let detail = text(subtitle, .footnote, muted: true)
        let arrow = UIImageView(image: UIImage(systemName: "chevron.right"))
        arrow.tintColor = ScreenTheme.secondary
        arrow.setContentHuggingPriority(.required, for: .horizontal)
        let top = UIStackView(arrangedSubviews: [Graphite.badge(symbol), UIView(), arrow])
        top.alignment = .center
        let panel = Graphite.panel([top, name, detail], spacing: 8)
        panel.isUserInteractionEnabled = false
        panel.accessibilityElementsHidden = true
        panel.translatesAutoresizingMaskIntoConstraints = false
        button.addSubview(panel)
        NSLayoutConstraint.activate([
            panel.leadingAnchor.constraint(equalTo: button.leadingAnchor),
            panel.trailingAnchor.constraint(equalTo: button.trailingAnchor),
            panel.topAnchor.constraint(equalTo: button.topAnchor),
            panel.bottomAnchor.constraint(equalTo: button.bottomAnchor),
            button.heightAnchor.constraint(greaterThanOrEqualToConstant: 155),
        ])
        button.accessibilityLabel = title
        button.accessibilityHint = subtitle
        button.addAction(UIAction { _ in handler() }, for: .touchUpInside)
        button.configuration = .plain()
        button.configurationUpdateHandler = { button in
            panel.backgroundColor = button.isHighlighted ? ScreenTheme.control : ScreenTheme.surface
        }
        return button
    }

    private func layoutModules() {
        for button in modules {
            (button.superview as? UIStackView)?.removeArrangedSubview(button)
            button.removeFromSuperview()
        }
        for row in moduleGrid.arrangedSubviews {
            moduleGrid.removeArrangedSubview(row)
            row.removeFromSuperview()
        }
        if traitCollection.preferredContentSizeCategory.isAccessibilityCategory {
            modules.forEach(moduleGrid.addArrangedSubview)
            return
        }
        for index in stride(from: 0, to: modules.count, by: 2) {
            let row = UIStackView(arrangedSubviews: Array(modules[index..<index+2]))
            row.spacing = 14
            row.distribution = .fillEqually
            moduleGrid.addArrangedSubview(row)
        }
    }

    override func viewWillAppear(_ animated: Bool) {
        super.viewWillAppear(animated)
        navigationController?.setNavigationBarHidden(true, animated: animated)
    }

    override func viewWillDisappear(_ animated: Bool) {
        super.viewWillDisappear(animated)
        navigationController?.setNavigationBarHidden(false, animated: animated)
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
#if DEBUG
        if !openedShutterForTest && ProcessInfo.processInfo.environment["MOSAICO_SHUTTER_TEST"] == "1" {
            openedShutterForTest = true
            screen.openShutterOnAppear = true
            navigationController?.pushViewController(screen, animated: false)
            return
        }
#endif
        if BoardWiFi.shared.hasPairedBoard { board.check() }
    }

    private func connectWiFi() {
        guard !joiningWiFi, !board.hotspotReachable,
              UIApplication.shared.applicationState == .active else { return }
        joiningWiFi = true
        refreshWiFi()
        Task {
            defer {
                joiningWiFi = false
                refreshWiFi()
                board.check(restart: true)
            }
            do {
                try await BoardWiFi.shared.joinScreenHotspot()
                board.start()
            } catch BoardWiFi.JoinError.cancelled {
                // Keep the manual retry available after the user declines.
            } catch {
                guard navigationController?.topViewController === self,
                      presentedViewController == nil else { return }
                explain("连接开发板 Wi-Fi", error.localizedDescription)
            }
        }
    }

    private func refreshWiFi() {
        let title: String
        if joiningWiFi {
            title = "请确认加入 Mosaico-Screen…"
        } else if board.hotspotReachable {
            title = "● 开发板已连接"
        } else if board.checking || (!board.hasChecked && BoardWiFi.shared.hasPairedBoard) {
            title = "正在检查开发板连接…"
        } else {
            title = "● 开发板未连接"
        }
        wifiStatus?.text = title
        wifiStatus?.textColor = board.hotspotReachable ? ScreenTheme.ready : ScreenTheme.accent
        networkDescription?.isHidden = !board.hotspotReachable
        wifiButton?.isHidden = board.hotspotReachable
        wifiButton?.isEnabled = !joiningWiFi && !board.hotspotReachable
    }
}

class PlainPage: UIViewController {
    let stack = UIStackView()
    override var preferredStatusBarStyle: UIStatusBarStyle { .lightContent }
    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = ScreenTheme.background
        let appearance = UINavigationBarAppearance()
        appearance.configureWithDefaultBackground()
        appearance.titleTextAttributes = [.foregroundColor: ScreenTheme.foreground]
        appearance.shadowColor = .clear
        navigationItem.standardAppearance = appearance
        navigationItem.scrollEdgeAppearance = appearance
        navigationController?.navigationBar.tintColor = ScreenTheme.foreground
        let scroll = UIScrollView()
        scroll.alwaysBounceVertical = false
        stack.axis = .vertical; stack.spacing = 16
        scroll.translatesAutoresizingMaskIntoConstraints = false
        stack.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(scroll); scroll.addSubview(stack)
        NSLayoutConstraint.activate([
            scroll.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            scroll.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            scroll.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
            scroll.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor),
            stack.leadingAnchor.constraint(equalTo: scroll.contentLayoutGuide.leadingAnchor, constant: 24),
            stack.trailingAnchor.constraint(equalTo: scroll.contentLayoutGuide.trailingAnchor, constant: -24),
            stack.topAnchor.constraint(equalTo: scroll.contentLayoutGuide.topAnchor, constant: 16),
            stack.bottomAnchor.constraint(equalTo: scroll.contentLayoutGuide.bottomAnchor, constant: -24),
            stack.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor, constant: -48)
        ])
    }
    func text(_ value: String, _ style: UIFont.TextStyle = .body, muted: Bool = false) -> UILabel {
        let label = UILabel(); label.text = value; label.numberOfLines = 0
        label.font = .preferredFont(forTextStyle: style)
        label.adjustsFontForContentSizeCategory = true
        label.textColor = muted ? ScreenTheme.secondary : ScreenTheme.foreground
        return label
    }
    @discardableResult
    func heading(_ title: String) -> UILabel {
        let label = text(title, .largeTitle)
        label.accessibilityTraits.insert(.header)
        stack.addArrangedSubview(label)
        return label
    }

    func header(_ title: String, subtitle: String) {
        let heading = text(title, .largeTitle)
        heading.accessibilityTraits.insert(.header)
        let help = UIButton(type: .system)
        help.setImage(UIImage(systemName: "questionmark.circle"), for: .normal)
        help.tintColor = ScreenTheme.foreground
        help.accessibilityLabel = "使用帮助"
        help.widthAnchor.constraint(equalToConstant: 48).isActive = true
        help.heightAnchor.constraint(greaterThanOrEqualToConstant: 48).isActive = true
        help.addAction(UIAction { [weak self] _ in self?.showHelp() }, for: .touchUpInside)
        let row = UIStackView(arrangedSubviews: [heading, help]); row.alignment = .center
        row.spacing = 12
        stack.addArrangedSubview(row)
        let caption = text(subtitle, .subheadline, muted: true)
        stack.addArrangedSubview(caption)
        stack.setCustomSpacing(28, after: caption)
    }
    func section(_ value: String) {
        let label = text(value, .subheadline, muted: true)
        label.accessibilityTraits.insert(.header)
        stack.addArrangedSubview(label)
    }
    func line() {
        stack.addArrangedSubview(Graphite.divider())
    }
    func row(_ title: String, value: String) {
        let left = text(title), right = text(value)
        right.textAlignment = .right
        let row = UIStackView(arrangedSubviews: [left, right])
        row.spacing = 16; row.distribution = .fillEqually
        stack.addArrangedSubview(row); line()
    }
    @discardableResult func action(_ title: String, handler: @escaping () -> Void) -> UIButton {
        let button = UIButton(type: .system)
        button.setTitle(title, for: .normal); button.tintColor = ScreenTheme.foreground
        button.contentHorizontalAlignment = .leading
        button.titleLabel?.font = .preferredFont(forTextStyle: .body)
        button.titleLabel?.adjustsFontForContentSizeCategory = true
        button.titleLabel?.numberOfLines = 0
        button.heightAnchor.constraint(greaterThanOrEqualToConstant: 48).isActive = true
        button.addAction(UIAction { _ in handler() }, for: .touchUpInside)
        stack.addArrangedSubview(button)
        return button
    }
    func tool(_ title: String, subtitle: String, symbol: String, card: Bool = false,
              handler: @escaping () -> Void) {
        let button = UIButton(type: .system)
        var config = UIButton.Configuration.plain()
        config.title = title; config.subtitle = subtitle
        let artwork = UIImage(named: symbol)?.withRenderingMode(.alwaysOriginal)
        config.image = artwork ?? UIImage(systemName: symbol)
        if artwork == nil {
            config.preferredSymbolConfigurationForImage = UIImage.SymbolConfiguration(pointSize: 24, weight: .regular)
        }
        config.imagePadding = 16; config.titleAlignment = .leading
        config.baseForegroundColor = ScreenTheme.foreground
        config.contentInsets = NSDirectionalEdgeInsets(top: 18, leading: card ? 18 : 0, bottom: 18,
                                                        trailing: card ? 50 : 28)
        if card {
            config.background.backgroundColor = ScreenTheme.surface
            config.background.cornerRadius = 16
            if artwork == nil { config.imageColorTransformer = UIConfigurationColorTransformer { _ in ScreenTheme.accent } }
        }
        config.titleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { attributes in
            var attributes = attributes; attributes.font = UIFont.preferredFont(forTextStyle: .headline)
            return attributes
        }
        config.subtitleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { attributes in
            var attributes = attributes; attributes.font = UIFont.preferredFont(forTextStyle: .subheadline)
            attributes.foregroundColor = ScreenTheme.secondary; return attributes
        }
        button.configuration = config
        button.contentHorizontalAlignment = .leading
        button.titleLabel?.adjustsFontForContentSizeCategory = true
        button.titleLabel?.numberOfLines = 0
        button.subtitleLabel?.adjustsFontForContentSizeCategory = true
        button.subtitleLabel?.numberOfLines = 0
        button.heightAnchor.constraint(greaterThanOrEqualToConstant: card ? 88 : 72).isActive = true
        button.accessibilityLabel = title
        button.accessibilityHint = subtitle
        let arrow = UIImageView(image: UIImage(systemName: "chevron.right"))
        arrow.tintColor = ScreenTheme.secondary; arrow.isAccessibilityElement = false
        arrow.translatesAutoresizingMaskIntoConstraints = false
        button.addSubview(arrow)
        NSLayoutConstraint.activate([
            arrow.trailingAnchor.constraint(equalTo: button.trailingAnchor, constant: card ? -18 : 0),
            arrow.centerYAnchor.constraint(equalTo: button.centerYAnchor)
        ])
        button.addAction(UIAction { _ in handler() }, for: .touchUpInside)
        stack.addArrangedSubview(button)
        if !card { line() }
    }

    @discardableResult
    func primaryAction(_ title: String, symbol: String, handler: @escaping () -> Void) -> UIButton {
        let button = Graphite.button(title, symbol: symbol, primary: true, handler: handler)
        stack.addArrangedSubview(button)
        return button
    }

    func explain(_ title: String, _ message: String) {
        let alert = UIAlertController(title: title, message: message, preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "知道了", style: .cancel))
        present(alert, animated: true)
    }
    func showHelp() { navigationController?.pushViewController(HelpController(), animated: true) }
    func openBoardPairing(connected: @escaping () -> Void) {
        navigationController?.pushViewController(BoardPairingController(connected: connected), animated: true)
    }

    func wifiHelp() {
        openBoardPairing {}
    }
    func joinBoardWiFi(button: UIButton?, completion: @escaping () -> Void) {
        button?.isEnabled = false
        Task {
            defer { button?.isEnabled = true }
            do {
                try await BoardWiFi.shared.joinScreenHotspot()
                completion()
            } catch BoardWiFi.JoinError.cancelled {
                return
            } catch {
                guard navigationController?.topViewController === self else { return }
                explain("连接开发板 Wi-Fi", error.localizedDescription)
            }
        }
    }
}

// Keep the real ReplayKit control and its system confirmation, not a synthetic tap.
private final class AboutController: PlainPage {
    override func viewDidLoad() {
        super.viewDidLoad()
        title = NSLocalizedString("about.title", comment: "")
        heading("拼格台")
        stack.addArrangedSubview(text("TileRelay", .title3, muted: true))
        stack.addArrangedSubview(text(NSLocalizedString("about.description", comment: "")))

        let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String
        let build = Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String
        if let version, let build {
            row(NSLocalizedString("about.version", comment: ""), value: "\(version) (\(build))")
        }
        let privacy = Graphite.link(NSLocalizedString("privacy.title", comment: ""), symbol: "hand.raised") { [weak self] in
            self?.navigationController?.pushViewController(PrivacyPolicyController(), animated: true)
        }
        privacy.accessibilityIdentifier = "privacy-policy"
        stack.addArrangedSubview(privacy)
    }
}

private final class PrivacyPolicyController: PlainPage {
    override func viewDidLoad() {
        super.viewDidLoad()
        heading(NSLocalizedString("privacy.title", comment: ""))
        if let raw = Bundle.main.object(forInfoDictionaryKey: "PocketConsolePrivacyPolicyURL") as? String,
           let url = URL(string: raw), url.scheme?.lowercased() == "https", let host = url.host, !host.isEmpty,
           url.user == nil, url.password == nil {
            stack.addArrangedSubview(Graphite.link(NSLocalizedString("privacy.website", comment: ""), symbol: "safari") {
                UIApplication.shared.open(url)
            })
        }
        for section in ["connection", "media", "radio", "control"] {
            let title = text(NSLocalizedString("privacy.\(section).title", comment: ""), .headline)
            title.accessibilityTraits.insert(.header)
            let body = text(NSLocalizedString("privacy.\(section).body", comment: ""))
            stack.addArrangedSubview(Graphite.panel([title, body]))
        }
    }
}

final class SharePicker: RPSystemBroadcastPickerView {
    override func layoutSubviews() {
        super.layoutSubviews()
        for case let button as UIButton in subviews {
            button.frame = bounds
            button.configuration = Graphite.configuration("开始分享屏幕", primary: true)
            button.titleLabel?.adjustsFontForContentSizeCategory = true
            button.titleLabel?.numberOfLines = 0
            button.isEnabled = isUserInteractionEnabled
            button.accessibilityLabel = "开始分享屏幕"
            button.accessibilityHint = "打开系统广播面板，需要确认后开始分享"
        }
    }
}

@available(iOS 18.4, *)
private final class ShutterSetup: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    private static let service = CBUUID(string: "C5B53435-1C98-414B-BB60-38F218855DB3")
    private static let verification = CBUUID(string: "C5B53435-1C98-414B-BB60-38F218855DB4")
    private let session = ASAccessorySession()
    private let log = Logger(subsystem: "com.timwangjp.mosaico", category: "shutter")
    private let onStatus: (String) -> Void
    private var central: CBCentralManager?
    private var accessory: ASAccessory?
    private var peripheral: CBPeripheral?
    private var timeout: DispatchWorkItem?
    private var activating = false
    private var ready = false
    private var showingPicker = false
    private var pickedAccessory: ASAccessory?

    init(onStatus: @escaping (String) -> Void) {
        self.onStatus = onStatus
    }

    func open(fresh: Bool = false) {
        guard !showingPicker, !activating, accessory == nil else { return }
        if ready {
            openOrReconnect(fresh: fresh)
            return
        }
        activating = true
        session.activate(on: .main) { [weak self] event in
            guard let self else { return }
            switch event.eventType {
            case .activated:
                self.activating = false
                self.ready = true
                self.openOrReconnect(fresh: fresh)
            case .accessoryAdded:
                self.pickedAccessory = event.accessory
            case .pickerSetupPairing:
                self.log.info("Shutter system pairing started")
            case .pickerSetupFailed:
                self.pickedAccessory = nil
                let failure = event.error as NSError?
                self.log.info("Shutter system pairing failed: \(failure?.domain ?? "unknown", privacy: .public) \(failure?.code ?? 0)")
                self.onStatus("iPhone 未完成快门配对。")
            case .pickerDidDismiss:
                self.showingPicker = false
                if let accessory = self.pickedAccessory {
                    self.pickedAccessory = nil
                    self.verify(accessory)
                }
            case .invalidated:
                self.activating = false
                self.ready = false
                self.showingPicker = false
                self.pickedAccessory = nil
                self.onStatus("配对已中断，请返回后重新打开投屏页面。")
            default:
                break
            }
        }
    }

    private func openOrReconnect(fresh: Bool) {
        if !fresh, let existing = session.accessories.first(where: { $0.descriptor.bluetoothServiceUUID == Self.service }) {
            verify(existing)
        } else {
            showPicker()
        }
    }

    private func showPicker() {
        let descriptor = ASDiscoveryDescriptor()
        descriptor.bluetoothServiceUUID = Self.service
        descriptor.bluetoothNameSubstring = "Mosaico-Shutter"
        descriptor.supportedOptions = [.bluetoothHID, .bluetoothPairingLE]
        let image = UIImage(named: "module_camera") ?? UIImage(systemName: "camera") ?? UIImage()
        let item = ASPickerDisplayItem(name: "Mosaico-Shutter", productImage: image, descriptor: descriptor)
        showingPicker = true
        session.showPicker(for: [item]) { [weak self] error in
            guard let error else { return }
            DispatchQueue.main.async {
                self?.showingPicker = false
                let error = error as NSError
                if error.domain == ASError.errorDomain && error.code == ASError.userCancelled.rawValue { return }
                self?.log.info("Shutter picker returned \(error.domain, privacy: .public) \(error.code)")
                self?.onStatus("无法打开配对。请确认 iPhone 与开发板的蓝牙均已开启。")
            }
        }
    }

    private func verify(_ accessory: ASAccessory) {
        guard self.accessory == nil else { return }
        self.accessory = accessory
        onStatus("正在验证蓝牙连接…")
        let timeout = DispatchWorkItem { [weak self] in self?.finishVerification(success: false) }
        self.timeout = timeout
        DispatchQueue.main.asyncAfter(deadline: .now() + 45, execute: timeout)
        if let central {
            connect(using: central)
        } else {
            central = CBCentralManager(delegate: self, queue: .main)
        }
    }

    private func connect(using central: CBCentralManager) {
        guard central.state == .poweredOn, let accessory else { return }
        guard let identifier = accessory.bluetoothIdentifier,
              let peripheral = central.retrievePeripherals(withIdentifiers: [identifier]).first else {
            finishVerification(success: false)
            return
        }
        self.peripheral = peripheral
        peripheral.delegate = self
        if peripheral.state == .connected {
            peripheral.discoverServices([Self.service])
        } else {
            central.connect(peripheral)
        }
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        connect(using: central)
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        if accessory != nil { peripheral.discoverServices([Self.service]) }
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) {
        retryConnection(central, peripheral: peripheral, error: error)
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) {
        retryConnection(central, peripheral: peripheral, error: error)
    }

    private func retryConnection(_ central: CBCentralManager, peripheral: CBPeripheral, error: Error?) {
        guard let accessory, self.peripheral === peripheral else { return }
        if let failure = error as NSError? {
            log.info("Shutter connection lost: \(failure.domain, privacy: .public) \(failure.code)")
        }
        DispatchQueue.main.asyncAfter(deadline: .now() + 1) { [weak self] in
            guard self?.accessory === accessory, self?.peripheral === peripheral else { return }
            self?.connect(using: central)
        }
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard error == nil, let service = peripheral.services?.first(where: { $0.uuid == Self.service }) else {
            finishVerification(success: false)
            return
        }
        peripheral.discoverCharacteristics([Self.verification], for: service)
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard error == nil, let characteristic = service.characteristics?.first(where: { $0.uuid == Self.verification }) else {
            finishVerification(success: false)
            return
        }
        peripheral.readValue(for: characteristic)
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        guard let accessory, characteristic.uuid == Self.verification else { return }
        if let failure = error as NSError? {
            log.info("Shutter protected read returned \(failure.domain, privacy: .public) \(failure.code)")
            if failure.domain == CBATTErrorDomain,
               [CBATTError.insufficientAuthentication.rawValue, CBATTError.insufficientEncryption.rawValue]
                .contains(failure.code) {
                DispatchQueue.main.asyncAfter(deadline: .now() + 1) { [weak self] in
                    guard self?.accessory === accessory, peripheral.state == .connected else { return }
                    peripheral.readValue(for: characteristic)
                }
                return
            }
        }
        finishVerification(success: error == nil && characteristic.value == Data([1]))
    }

    private func finishVerification(success: Bool) {
        guard accessory != nil else { return }
        self.accessory = nil
        log.info("Shutter encrypted read verified: \(success)")
        timeout?.cancel()
        timeout = nil
        let failure = "快门蓝牙连接未通过验证。请确认开发板已更新且蓝牙开启，再重试。"
        let complete = "快门蓝牙连接已验证。投屏时打开系统相机，短按开发板 BOOT 键。"
        if !success {
            if let peripheral { central?.cancelPeripheralConnection(peripheral) }
            onStatus(failure)
        } else {
            onStatus(complete)
        }
    }

    deinit {
        timeout?.cancel()
        session.invalidate()
    }
}

final class ScreenViewController: PlainPage {
#if DEBUG
    var openShutterOnAppear = false
    private var openShutterForTest: (() -> Void)?
#endif
    private let board: BoardConnection
    var openTools: (() -> Void)?
    private let picker = SharePicker(frame: .zero)
    private let status = UILabel()
    private let detail = UILabel()
    private var connectButton: UIButton?
    private var wifiProgress: String?
    private var wifiHint: String?
    init(board: BoardConnection) { self.board = board; super.init(nibName: nil, bundle: nil) }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }
    override func viewDidLoad() {
        super.viewDidLoad()
        heading("投屏")
        stack.addArrangedSubview(text("将 iPhone 画面分享至开发板", .subheadline, muted: true))

        func endpoint(_ title: String, symbol: String) -> UIStackView {
            let label = text(title, .footnote, muted: true)
            label.textAlignment = .center
            let icon = Graphite.badge(symbol)
            let endpoint = UIStackView(arrangedSubviews: [icon, label])
            endpoint.axis = .vertical
            endpoint.alignment = .center
            endpoint.spacing = 8
            return endpoint
        }
        let source = endpoint("iPhone", symbol: "iphone")
        let target = endpoint("开发板", symbol: "display")
        let direction = UIImageView(image: UIImage(systemName: "arrow.right"))
        direction.tintColor = ScreenTheme.accent
        direction.contentMode = .center
        let transfer = UIStackView(arrangedSubviews: [source, direction, target])
        transfer.distribution = .fillEqually
        transfer.alignment = .center
        transfer.accessibilityElementsHidden = true
        transfer.heightAnchor.constraint(greaterThanOrEqualToConstant: 112).isActive = true

        let name = text(BoardHotspot.ssid, .headline)
        status.numberOfLines = 0
        status.font = .preferredFont(forTextStyle: .subheadline)
        status.adjustsFontForContentSizeCategory = true
        status.accessibilityTraits.insert(.updatesFrequently)
        detail.numberOfLines = 0
        detail.font = .preferredFont(forTextStyle: .subheadline)
        detail.adjustsFontForContentSizeCategory = true
        detail.textColor = ScreenTheme.secondary
        let device = Graphite.panel([transfer, Graphite.divider(), name, status, detail])
        stack.addArrangedSubview(device)

        let connect = Graphite.button("连接开发板 Wi-Fi") { [weak self] in
            self?.connectWiFi()
        }
        connectButton = connect
        stack.addArrangedSubview(connect)
        picker.preferredExtension = (Bundle.main.bundleIdentifier ?? "") + ".broadcast"
        picker.showsMicrophoneButton = false
        picker.heightAnchor.constraint(greaterThanOrEqualToConstant: 56).isActive = true
        stack.addArrangedSubview(picker)
        let hint = text("在系统面板确认，仅传输画面", .footnote, muted: true)
        hint.textAlignment = .center
        stack.addArrangedSubview(hint)
        stack.setCustomSpacing(26, after: hint)
        stack.addArrangedSubview(Graphite.link("检查连接") { [weak self] in self?.board.check(restart: true) })
        if #available(iOS 18.4, *) {
            let shutterStatus = text("", .footnote, muted: true)
            shutterStatus.isHidden = true
            let setup = ShutterSetup { [weak shutterStatus] message in
                shutterStatus?.text = message
                shutterStatus?.isHidden = false
                UIAccessibility.post(notification: .announcement, argument: message)
            }
#if DEBUG
            openShutterForTest = { setup.open(fresh: true) }
#endif
            stack.addArrangedSubview(Graphite.link("配对快门", subtitle: "用开发板 BOOT 键拍照",
                                                  symbol: "camera") { setup.open() })
            stack.addArrangedSubview(shutterStatus)
        }
        stack.addArrangedSubview(Graphite.link("投屏工具与诊断", subtitle: "运动测试、实时统计与使用帮助",
                                              symbol: "questionmark.circle") { [weak self] in self?.openTools?() })
        refresh()
    }
    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        board.check()
#if DEBUG
        if openShutterOnAppear {
            openShutterOnAppear = false
            DispatchQueue.main.asyncAfter(deadline: .now() + .seconds(1)) { [weak self] in
                self?.openShutterForTest?()
            }
        }
#endif
    }
    private func connectWiFi() {
        guard wifiProgress == nil else { return }
        wifiHint = nil
        wifiProgress = "正在请求连接 Mosaico-Screen…"
        refresh()
        Task {
            defer {
                wifiProgress = nil
                refresh()
            }
            do {
                try await BoardWiFi.shared.joinScreenHotspot()
                board.start()
                wifiProgress = "正在检查开发板连接…"
                refresh()
                await board.check(restart: true).value
                if !board.hotspotReachable {
                    wifiHint = "暂时无法访问开发板。请确认开发板停在映屏页，并在 iPhone 设置中允许 \(AppIdentity.displayName) 访问本地网络。"
                }
            } catch {
                wifiHint = error.localizedDescription
                board.check(restart: true)
            }
        }
    }
    func refresh() {
        guard isViewLoaded else { return }
        if board.hotspotReachable { wifiHint = nil }
        status.text = wifiProgress ?? (board.connected ? "● 映屏已就绪" : board.hotspotReachable ? "● 热点已连接"
            : board.checking ? "正在检查连接…" : "尚未连接开发板")
        status.textColor = board.hotspotReachable ? ScreenTheme.ready : ScreenTheme.secondary
        detail.isHidden = board.connected
        detail.text = wifiHint ?? "连接 Mosaico-Screen 后开始投屏，开发板会自动打开映屏。"
        connectButton?.isHidden = board.hotspotReachable && wifiProgress == nil
        connectButton?.isEnabled = wifiProgress == nil
        picker.setNeedsLayout()
    }
}

final class ToolsController: PlainPage {
    private let board: BoardConnection
    private weak var diagnostics: DiagnosticsController?
    private weak var statistics: StatisticsController?
    init(board: BoardConnection) { self.board = board; super.init(nibName: nil, bundle: nil) }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }
    override func viewDidLoad() {
        super.viewDidLoad(); stack.spacing = 0
        header("工具与诊断", subtitle: "检查连接与画面传输")
        tool("运动测试", subtitle: "检查画面运动效果", symbol: "figure.run") { [weak self] in
            self?.navigationController?.pushViewController(MotionController(), animated: true)
        }
        tool("相机测试", subtitle: "检查相机画面传输", symbol: "camera") { [weak self] in self?.openCamera() }
        tool("连接检查", subtitle: "确认开发板连接状态", symbol: "checkmark.square") { [weak self] in
            guard let self else { return }
            let page = DiagnosticsController(board: self.board); self.diagnostics = page
            self.navigationController?.pushViewController(page, animated: true)
        }
        tool("实时统计", subtitle: "查看传输数据统计", symbol: "chart.bar.fill") { [weak self] in
            guard let self else { return }
            let page = StatisticsController(board: self.board); self.statistics = page
            self.navigationController?.pushViewController(page, animated: true)
        }
        tool("使用帮助", subtitle: "连接、分享与板上操作", symbol: "book") { [weak self] in self?.showHelp() }
    }
    private func openCamera() {
        let page = CameraTestController()
        navigationController?.pushViewController(page, animated: true)
    }
    func refresh() { diagnostics?.refresh(); statistics?.refresh() }
}

final class DiagnosticsController: PlainPage {
    private let board: BoardConnection
    private let status = UILabel()
    private let network = UILabel()
    private var checkButton: UIButton?
    private var joinButton: UIButton?
    init(board: BoardConnection) { self.board = board; super.init(nibName: nil, bundle: nil) }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }
    override func viewDidLoad() {
        super.viewDidLoad(); title = "连接检查"
        stack.addArrangedSubview(text("开发板连接", .title2))
        for label in [status, network] {
            label.numberOfLines = 0; label.font = .preferredFont(forTextStyle: .body)
            label.adjustsFontForContentSizeCategory = true; label.textColor = ScreenTheme.secondary
            stack.addArrangedSubview(label)
        }
        row("连接目标", value: BoardHotspot.ssid)
        checkButton = action("重新检查连接") { [weak self] in self?.board.check() }
        joinButton = action("连接开发板 Wi-Fi") { [weak self] in
            guard let self else { return }
            self.joinBoardWiFi(button: self.joinButton) { [weak self] in self?.board.check() }
        }
        action("连接与配对") { [weak self] in self?.wifiHelp() }
        action("本地网络权限说明") { [weak self] in
            self?.explain("本地网络权限", "请在 iPhone 设置中允许映屏访问本地网络。已连接 Wi-Fi 不代表开发板已就绪，仍需在板上打开映屏。")
        }
        refresh()
    }
    func refresh() {
        guard isViewLoaded else { return }
        status.text = board.connected ? "开发板可达，已就绪" : "开发板尚不可达，请检查 Wi-Fi、板上的映屏及本地网络权限"
        network.text = "点击连接按钮后，在 iOS 系统弹窗中确认加入。"
        checkButton?.isEnabled = !board.checking
        checkButton?.setTitle(board.checking ? "正在检查…" : "重新检查连接", for: .normal)
    }
}

final class StatisticsController: PlainPage {
    private let board: BoardConnection
    private let metrics = UILabel()
    init(board: BoardConnection) { self.board = board; super.init(nibName: nil, bundle: nil) }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }
    override func viewDidLoad() {
        super.viewDidLoad(); title = "实时统计"
        metrics.numberOfLines = 0; metrics.font = .preferredFont(forTextStyle: .body)
        metrics.adjustsFontForContentSizeCategory = true; metrics.textColor = ScreenTheme.foreground
        stack.addArrangedSubview(metrics)
        stack.addArrangedSubview(text("开始分享后更新实测数据。静止画面的帧率不能代表连续运动性能。以下为开发板上报计数，不代表测得的物理屏幕帧率。", .footnote, muted: true))
        refresh()
    }
    func refresh() {
        guard isViewLoaded else { return }
        guard board.connected, let info = board.info else {
            metrics.text = "上报帧率   — 帧/秒\n显示耗时   — 毫秒\n传输分辨率   —"; return
        }
        let fps = board.fps.map { String(format: "%.1f", $0) } ?? "—"
        let render = info.renderMicroseconds.map { String(format: "%.1f", Double($0) / 1000) } ?? "—"
        let edge = info.streamEdge.map { "\($0) × \($0)" } ?? "—"
        metrics.text = "上报帧率   \(fps) 帧/秒\n显示耗时   \(render) 毫秒\n传输分辨率   \(edge)\n\nJPEG / 放大 / 刷屏\n\(info.decodeMicroseconds.map { String(format: "%.1f", Double($0)/1000) } ?? "—") / \(info.scaleMicroseconds.map { String(format: "%.1f", Double($0)/1000) } ?? "—") / \(info.lcdMicroseconds.map { String(format: "%.1f", Double($0)/1000) } ?? "—") 毫秒"
    }
}

final class HelpController: PlainPage {
    override func viewDidLoad() {
        super.viewDidLoad(); title = "使用帮助"
        section("连接与分享")
        stack.addArrangedSubview(text("1. 在开发板打开映屏。\n2. 在 App 点「连接开发板 Wi-Fi」，在系统提示中确认加入。\n3. 允许本地网络访问。\n4. 点击开始分享屏幕，在系统面板中确认。"))
        action("重新配对开发板") { [weak self] in self?.wifiHelp() }
        section("停止分享")
        stack.addArrangedSubview(text("点击 iPhone 顶部的系统广播标志，选择停止。"))
        section("板上操作")
        row("单击红色 AI 键", value: "调整画面大小")
        row("单击 BOOT 键", value: "触发相机快门")
        action("蓝牙快门配对") { [weak self] in
            if #available(iOS 18.4, *) {
                self?.explain("蓝牙快门", "在「投屏 → 配对快门」中选择 Mosaico-Shutter。开始投屏后打开 iPhone 系统相机的拍照模式，短按 USB-C 旁的 BOOT 键拍照。")
            } else {
                self?.explain("蓝牙快门", "App 内配对需要 iOS 18.4 或更新版本。也可以在「设置 → 蓝牙」里配对 Mosaico-Shutter。")
            }
        }
        stack.addArrangedSubview(text("仅传输画面，不传输声音。相机测试前，请关闭电脑端远程查看。", .footnote, muted: true))
    }
}

final class MotionController: PlainPage {
    private let motion = MotionTestView()
    private var displayLink: CADisplayLink?
    private var button: UIButton?
    private var observer: NSObjectProtocol?
    override func viewDidLoad() {
        super.viewDidLoad(); title = "运动测试"
        stack.addArrangedSubview(text("观察连续运动画面", .title2))
        stack.addArrangedSubview(text("分享屏幕后，用开发板观察色块运动是否连贯。", .body, muted: true))
        motion.heightAnchor.constraint(equalToConstant: 240).isActive = true
        stack.addArrangedSubview(motion)
        button = action("开始运动测试") { [weak self] in self?.toggleMotion() }
        stack.addArrangedSubview(text("测试画面使用 60Hz 更新请求，不代表传输或开发板实际达到 60 帧。启用减弱动态效果时，默认保持静止，可手动开始。", .footnote, muted: true))
        observer = NotificationCenter.default.addObserver(forName: UIApplication.willResignActiveNotification, object: nil, queue: .main) { [weak self] _ in self?.stopMotion() }
    }
    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        if !UIAccessibility.isReduceMotionEnabled { startMotion() }
    }
    override func viewDidDisappear(_ animated: Bool) { super.viewDidDisappear(animated); stopMotion() }
    deinit { if let observer { NotificationCenter.default.removeObserver(observer) } }
    private func startMotion() {
        guard displayLink == nil else { return }
        let link = CADisplayLink(target: self, selector: #selector(animate(_:)))
        link.preferredFrameRateRange = CAFrameRateRange(minimum: 60, maximum: 60, preferred: 60)
        link.add(to: .main, forMode: .common); displayLink = link
        button?.setTitle("暂停运动测试", for: .normal)
    }
    private func stopMotion() {
        displayLink?.invalidate(); displayLink = nil
        button?.setTitle("开始运动测试", for: .normal)
    }
    private func toggleMotion() { if displayLink == nil { startMotion() } else { stopMotion() } }
    @objc private func animate(_ link: CADisplayLink) {
        motion.phase = CGFloat(link.timestamp.truncatingRemainder(dividingBy: 1)); motion.setNeedsDisplay()
    }
}

final class MotionTestView: UIView {
    var phase: CGFloat = 0
    override func draw(_ rect: CGRect) {
        UIColor.darkGray.setFill(); UIRectFill(bounds)
        let colors: [UIColor] = [.red, .green, .blue, .white]
        let unit = bounds.width / 8
        for i in -2...10 {
            colors[(i + 12) % colors.count].setFill()
            UIRectFill(CGRect(x: (CGFloat(i) + phase * 2) * unit, y: 0, width: unit, height: bounds.height))
        }
        UIColor.black.setFill()
        UIRectFill(CGRect(x: phase * max(0, bounds.width - 12), y: 0, width: 12, height: bounds.height))
    }
}

final class CameraTestController: PlainPage, UIImagePickerControllerDelegate, UINavigationControllerDelegate {
    private var opening = false
    override func viewDidLoad() {
        super.viewDidLoad(); title = "相机测试"
        stack.addArrangedSubview(text("检查取景画面传输", .title2))
        stack.addArrangedSubview(text("先开始屏幕分享，再打开相机预览，在开发板上检查取景画面。测试前请关闭电脑端远程查看。", .body, muted: true))
        action("打开相机") { [weak self] in self?.openCamera() }
        stack.addArrangedSubview(text("此入口用于测试，不会将照片保存到相册。系统相机中的蓝牙快门操作说明见使用帮助。", .footnote, muted: true))
    }
    private func openCamera() {
        guard !opening, presentedViewController == nil else { return }
        guard UIImagePickerController.isSourceTypeAvailable(.camera) else {
            explain("相机不可用", "请在带摄像头的 iPhone 上测试；模拟器不提供相机画面。")
            return
        }
        opening = true
        AVCaptureDevice.requestAccess(for: .video) { [weak self] allowed in
            DispatchQueue.main.async {
                guard let self else { return }
                self.opening = false
                guard self.viewIfLoaded?.window != nil, self.presentedViewController == nil else { return }
                guard allowed else {
                    self.explain("需要相机权限", "请在 iPhone 设置中允许映屏访问相机，然后重新打开相机测试。")
                    return
                }
                let camera = UIImagePickerController()
                camera.sourceType = .camera; camera.cameraCaptureMode = .photo
                camera.delegate = self; camera.modalPresentationStyle = .fullScreen
                self.present(camera, animated: true)
            }
        }
    }
    func imagePickerControllerDidCancel(_ picker: UIImagePickerController) { picker.dismiss(animated: true) }
    func imagePickerController(_ picker: UIImagePickerController, didFinishPickingMediaWithInfo info: [UIImagePickerController.InfoKey: Any]) {
        // Test-only capture. No persistence, export or photo-library permission.
        picker.dismiss(animated: true)
    }
}
