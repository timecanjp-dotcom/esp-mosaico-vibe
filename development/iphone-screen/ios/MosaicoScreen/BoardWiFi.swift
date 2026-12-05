import Foundation
import NetworkExtension
import Security

@MainActor
final class BoardWiFi {
    static let shared = BoardWiFi()
    private var joining = false

    enum JoinError: LocalizedError {
        case cancelled, pending, credentials, unavailable, storage

        var errorDescription: String? {
            switch self {
            case .storage: return NSLocalizedString("pair.storage_error", comment: "")
            case .cancelled: return "已取消加入 Wi-Fi。"
            case .pending: return "系统正在处理 Wi-Fi 加入请求，请稍候。"
            case .credentials: return "请核对开发板屏幕显示的 Wi-Fi 名称和密码。"
            case .unavailable: return "iOS 未能加入热点。请确认 Wi-Fi 已开启、开发板热点已启动，也可从系统设置手动加入。"
            }
        }
    }

    private let credentialQuery: [String: Any] = [
        kSecClass as String: kSecClassGenericPassword,
        kSecAttrService as String: "com.timwangjp.mosaico.board-wifi",
        kSecAttrAccount as String: "Mosaico-Screen",
    ]

    private var password: String? {
        var query = credentialQuery
        query[kSecReturnData as String] = true
        var result: CFTypeRef?
        guard SecItemCopyMatching(query as CFDictionary, &result) == errSecSuccess,
              let data = result as? Data else { return nil }
        return String(data: data, encoding: .utf8)
    }

    var hasPairedBoard: Bool { password != nil }

    func forgetBoard() throws {
        let status = SecItemDelete(credentialQuery as CFDictionary)
        guard status == errSecSuccess || status == errSecItemNotFound else { throw JoinError.storage }
        NEHotspotConfigurationManager.shared.removeConfiguration(forSSID: BoardHotspot.ssid)
    }

    nonisolated static func pairingPassword(_ payload: String) -> String? {
        let prefix = "WIFI:T:WPA;S:\(BoardHotspot.ssid);P:"
        guard payload.hasPrefix(prefix), payload.hasSuffix(";;") else { return nil }
        let password = String(payload.dropFirst(prefix.count).dropLast(2))
        return isPairingPassword(password) ? password : nil
    }

    nonisolated static func isPairingPassword(_ password: String) -> Bool {
        password.utf8.count == 12 && password.utf8.allSatisfy { (97...122).contains($0) || (50...55).contains($0) }
    }

    func pair(password: String) async throws {
        guard Self.isPairingPassword(password) else { throw JoinError.credentials }
        try await join(ssid: BoardHotspot.ssid, password: password, temporary: false)
        let data = Data(password.utf8)
        let updated = SecItemUpdate(credentialQuery as CFDictionary, [kSecValueData as String: data] as CFDictionary)
        if updated == errSecItemNotFound {
            var newItem = credentialQuery
            newItem[kSecValueData as String] = data
            newItem[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly
            guard SecItemAdd(newItem as CFDictionary, nil) == errSecSuccess else { throw JoinError.storage }
        } else if updated != errSecSuccess { throw JoinError.storage }
    }

    func joinScreenHotspot() async throws {
        // Keep the network available while ReplayKit broadcasts from another app.
        try await join(ssid: BoardHotspot.ssid, password: password ?? BoardHotspot.defaultPassword, temporary: false)
    }

    func join(ssid: String, password: String, temporary: Bool) async throws {
        try Task.checkCancellation()
        guard !joining else { throw JoinError.pending }
        joining = true
        defer { joining = false }
        let configuration = NEHotspotConfiguration(ssid: ssid, passphrase: password, isWEP: false)
        configuration.joinOnce = temporary
        do {
            try await NEHotspotConfigurationManager.shared.apply(configuration)
        } catch let error as NSError where error.domain == NEHotspotConfigurationErrorDomain {
            switch NEHotspotConfigurationError(rawValue: error.code) {
            case .alreadyAssociated: break
            case .userDenied: throw JoinError.cancelled
            case .pending: throw JoinError.pending
            case .invalidSSID, .invalidWPAPassphrase: throw JoinError.credentials
            default: throw JoinError.unavailable
            }
        }
        try Task.checkCancellation()
    }

    // The system can accept the configuration before the hotspot has assigned an IP.
    func afterJoining<Value>(_ operation: () async throws -> Value) async throws -> Value {
        for _ in 0..<2 {
            do {
                return try await operation()
            } catch let error as URLError where [
                .cannotConnectToHost, .notConnectedToInternet, .networkConnectionLost, .timedOut,
                .dataNotAllowed
            ].contains(error.code) {
                try await Task.sleep(for: .milliseconds(600))
            }
        }
        return try await operation()
    }
}
