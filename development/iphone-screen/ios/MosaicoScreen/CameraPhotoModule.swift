import UIKit
import VisionKit
import AVFoundation

final class CameraPhotoController: PlainPage, DataScannerViewControllerDelegate {
    override func viewDidLoad() {
        super.viewDidLoad()
        title = "相机"
        stack.addArrangedSubview(text("相机", .largeTitle))
        stack.addArrangedSubview(text(
            "在开发板的「光影相机」选择「传到手机」。手机连接同一个 Wi-Fi，或加入板端分享页显示的热点。",
            .body, muted: true
        ))
        if DataScannerViewController.isSupported {
            tool("扫描二维码", subtitle: "对准开发板上的照片分享码", symbol: "qrcode.viewfinder", card: true) { [weak self] in
                self?.scan()
            }
        }
        action("打开已复制的照片分享链接") { [weak self] in self?.promptForLink() }
        stack.addArrangedSubview(text("也可用系统相机直接扫码。照片页面可以查看和下载原图。", .subheadline, muted: true))
    }

    private func scan() {
        if AVCaptureDevice.authorizationStatus(for: .video) == .notDetermined {
            AVCaptureDevice.requestAccess(for: .video) { [weak self] _ in
                DispatchQueue.main.async {
                    guard let self, self.viewIfLoaded?.window != nil else { return }
                    self.scan()
                }
            }
            return
        }
        guard DataScannerViewController.isAvailable else {
            notice("请在系统设置中允许 \(AppIdentity.displayName) 使用相机，或用系统相机扫码。")
            return
        }
        let scanner = DataScannerViewController(recognizedDataTypes: [.barcode(symbologies: [.qr])])
        scanner.delegate = self
        scanner.navigationItem.title = "扫描照片二维码"
        scanner.navigationItem.leftBarButtonItem = UIBarButtonItem(
            systemItem: .close, primaryAction: UIAction { [weak scanner] _ in
                scanner?.stopScanning()
                scanner?.dismiss(animated: true)
            }
        )
        present(UINavigationController(rootViewController: scanner), animated: true) { [weak self, weak scanner] in
            do {
                try scanner?.startScanning()
            } catch {
                scanner?.dismiss(animated: true) { self?.notice("无法启动扫码，请用系统相机扫描二维码。") }
            }
        }
    }

    func dataScanner(_ dataScanner: DataScannerViewController, didAdd addedItems: [RecognizedItem],
                     allItems: [RecognizedItem]) {
        for case .barcode(let barcode) in addedItems {
            guard let payload = barcode.payloadStringValue, let url = Self.photoURL(payload) else { continue }
            dataScanner.stopScanning()
            dataScanner.delegate = nil
            dataScanner.dismiss(animated: true) { [weak self] in self?.openGallery(url) }
            return
        }
    }

    private func promptForLink() {
        let dialog = UIAlertController(title: "照片分享链接", message: "请粘贴从板端二维码打开的照片页面地址。", preferredStyle: .alert)
        dialog.addTextField { field in
            field.placeholder = "http://"
            field.keyboardType = .URL
            field.autocorrectionType = .no
            field.autocapitalizationType = .none
        }
        dialog.addAction(UIAlertAction(title: "取消", style: .cancel))
        dialog.addAction(UIAlertAction(title: "打开", style: .default) { [weak self, weak dialog] _ in
            guard let address = dialog?.textFields?.first?.text, let url = Self.photoURL(address) else {
                self?.notice("请使用开发板上「传到手机」生成的照片分享链接。")
                return
            }
            self?.openGallery(url)
        })
        present(dialog, animated: true)
    }

    private func openGallery(_ url: URL) {
        UIApplication.shared.open(url, options: [:]) { [weak self] opened in
            if !opened { self?.notice("无法打开照片页面，请在系统浏览器中打开分享链接。") }
        }
    }

    static func photoURL(_ input: String) -> URL? {
        let value = input.trimmingCharacters(in: .whitespacesAndNewlines)
        guard value.range(of: #"\Ahttp://(?:[0-9]{1,3}\.){3}[0-9]{1,3}:8080/s/[0-9a-f]{32}/\z"#,
                          options: .regularExpression) != nil,
              let url = URL(string: value), let host = url.host else { return nil }
        let octets = host.split(separator: ".").compactMap { UInt8($0) }.map(Int.init)
        guard octets.count == 4, octets.map(String.init).joined(separator: ".") == host,
              (1...223).contains(octets[0]), octets[0] != 127 else { return nil }
        return url
    }

    private func notice(_ message: String) {
        let dialog = UIAlertController(title: nil, message: message, preferredStyle: .alert)
        dialog.addAction(UIAlertAction(title: "好", style: .default))
        present(dialog, animated: true)
    }
}

final class BoardPairingController: PlainPage, DataScannerViewControllerDelegate {
    private let connected: () -> Void
    private var pairing = false

    init(connected: @escaping () -> Void) {
        self.connected = connected
        super.init(nibName: nil, bundle: nil)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func viewDidLoad() {
        super.viewDidLoad()
        title = NSLocalizedString("pair.title", comment: "")
        heading(NSLocalizedString("pair.title", comment: ""))
        stack.addArrangedSubview(text(NSLocalizedString("pair.instructions", comment: ""), .body, muted: true))
        if DataScannerViewController.isSupported {
            primaryAction(NSLocalizedString("pair.scan", comment: ""), symbol: "qrcode.viewfinder") { [weak self] in
                self?.scan()
            }
        }
        action(NSLocalizedString("pair.enter_password", comment: "")) { [weak self] in self?.manualEntry() }
        action(NSLocalizedString("pair.already_joined", comment: "")) { [weak self] in self?.finish() }
        if BoardWiFi.shared.hasPairedBoard {
            action(NSLocalizedString("pair.forget", comment: "")) { [weak self] in self?.forget() }
        }
    }

    private func scan() {
        guard !pairing else { return }
        if AVCaptureDevice.authorizationStatus(for: .video) == .notDetermined {
            Task {
                guard await AVCaptureDevice.requestAccess(for: .video), viewIfLoaded?.window != nil else {
                    explain(NSLocalizedString("pair.title", comment: ""), NSLocalizedString("pair.camera_unavailable", comment: ""))
                    return
                }
                scan()
            }
            return
        }
        guard DataScannerViewController.isAvailable else {
            explain(NSLocalizedString("pair.title", comment: ""), NSLocalizedString("pair.camera_unavailable", comment: ""))
            return
        }
        let scanner = DataScannerViewController(recognizedDataTypes: [.barcode(symbologies: [.qr])])
        scanner.delegate = self
        scanner.navigationItem.title = NSLocalizedString("pair.scan", comment: "")
        scanner.navigationItem.leftBarButtonItem = UIBarButtonItem(systemItem: .close, primaryAction: UIAction { [weak scanner] _ in
            scanner?.stopScanning()
            scanner?.dismiss(animated: true)
        })
        present(UINavigationController(rootViewController: scanner), animated: true) { [weak self, weak scanner] in
            do { try scanner?.startScanning() }
            catch {
                scanner?.dismiss(animated: true) {
                    self?.explain(NSLocalizedString("pair.title", comment: ""), NSLocalizedString("pair.camera_unavailable", comment: ""))
                }
            }
        }
    }

    func dataScanner(_ dataScanner: DataScannerViewController, didAdd addedItems: [RecognizedItem], allItems: [RecognizedItem]) {
        for case .barcode(let barcode) in addedItems {
            guard let payload = barcode.payloadStringValue, let password = BoardWiFi.pairingPassword(payload) else { continue }
            dataScanner.stopScanning()
            dataScanner.delegate = nil
            dataScanner.dismiss(animated: true) { [weak self] in self?.pair(password) }
            return
        }
    }

    private func manualEntry() {
        guard !pairing else { return }
        let alert = UIAlertController(title: NSLocalizedString("pair.enter_password", comment: ""),
                                      message: nil, preferredStyle: .alert)
        alert.addTextField {
            $0.isSecureTextEntry = true
            $0.autocapitalizationType = .none
            $0.autocorrectionType = .no
        }
        alert.addAction(UIAlertAction(title: NSLocalizedString("pair.cancel", comment: ""), style: .cancel))
        alert.addAction(UIAlertAction(title: NSLocalizedString("pair.connect", comment: ""), style: .default) { [weak self, weak alert] _ in
            if let password = alert?.textFields?.first?.text { self?.pair(password) }
        })
        present(alert, animated: true)
    }

    private func pair(_ password: String) {
        guard !pairing else { return }
        pairing = true
        Task {
            defer { pairing = false }
            do {
                try await BoardWiFi.shared.pair(password: password)
                finish()
            } catch BoardWiFi.JoinError.cancelled {
                return
            } catch {
                explain(NSLocalizedString("pair.title", comment: ""), error.localizedDescription)
            }
        }
    }

    private func finish() {
        guard navigationController?.topViewController === self else { return }
        navigationController?.popViewController(animated: true)
        connected()
    }

    private func forget() {
        guard !pairing else { return }
        do {
            try BoardWiFi.shared.forgetBoard()
            finish()
        } catch {
            explain(NSLocalizedString("pair.title", comment: ""), error.localizedDescription)
        }
    }
}
