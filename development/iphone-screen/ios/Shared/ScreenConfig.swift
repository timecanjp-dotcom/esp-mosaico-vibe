import Foundation

enum AppIdentity {
    static var displayName: String {
        Bundle.main.object(forInfoDictionaryKey: "CFBundleDisplayName") as? String ?? "TileRelay"
    }
}

// Phone modules share the hotspot, but each module owns its protocol and timeouts.
enum BoardHotspot {
    static let ssid = "Mosaico-Screen"
    static let defaultPassword = "88888888"
    static let baseURL = URL(string: "http://192.168.4.1:8080")!
    static let residentURL = URL(string: "http://192.168.4.1:8081")!

    enum ActionError: LocalizedError {
        case busy, failed
        var errorDescription: String? {
            switch self {
            case .busy: return "开发板正在录音或处理其他操作，请完成后再切换。"
            case .failed: return "开发板未确认操作完成。请检查热点连接和开发板状态。"
            }
        }
    }

    static func perform(_ action: String) async throws {
        struct Receipt: Decodable { let id: UInt32 }
        let client = session(requestTimeout: 3, resourceTimeout: 5)
        defer { client.finishTasksAndInvalidate() }
        var request = URLRequest(url: residentURL.appending(path: "control/action"))
        request.httpMethod = "POST"
        request.httpBody = Data(action.utf8)
        request.setValue("1", forHTTPHeaderField: "X-Mosaico-Remote")
        let (data, response) = try await client.data(for: request)
        if (response as? HTTPURLResponse)?.statusCode == 409 { throw ActionError.busy }
        guard (response as? HTTPURLResponse)?.statusCode == 200, data.count < 64,
              let receipt = try? JSONDecoder().decode(Receipt.self, from: data), receipt.id > 0
        else { throw ActionError.failed }
        var components = URLComponents(url: residentURL.appending(path: "control/result"), resolvingAgainstBaseURL: false)!
        components.queryItems = [URLQueryItem(name: "id", value: String(receipt.id))]
        request = URLRequest(url: components.url!)
        request.setValue("1", forHTTPHeaderField: "X-Mosaico-Remote")
        for _ in 0..<24 {
            let (body, reply) = try await client.data(for: request)
            guard (reply as? HTTPURLResponse)?.statusCode == 200 else { throw ActionError.failed }
            switch String(decoding: body, as: UTF8.self) {
            case "done": return
            case "busy": throw ActionError.busy
            case "pending": try await Task.sleep(for: .milliseconds(250))
            default: throw ActionError.failed
            }
        }
        throw ActionError.failed
    }

    static func session(requestTimeout: TimeInterval, resourceTimeout: TimeInterval) -> URLSession {
        let config = URLSessionConfiguration.ephemeral
        config.timeoutIntervalForRequest = requestTimeout
        config.timeoutIntervalForResource = resourceTimeout
        config.httpMaximumConnectionsPerHost = 1
        config.allowsCellularAccess = false
        config.requestCachePolicy = .reloadIgnoringLocalCacheData
        config.urlCache = nil
        config.waitsForConnectivity = false
        return URLSession(configuration: config)
    }
}

enum ScreenConfig {
    static let edge = 480
    static let fps = 30.0
    // Fraction of vertical overflow cropped below the image in first zoom.
    static let firstZoomBottomCropFraction = 0.85
    static let maxFrameBytes = 262_144
    static let protocolVersion = 1

    static func session() -> URLSession {
        BoardHotspot.session(requestTimeout: 3, resourceTimeout: 5)
    }

    enum ReceiverError: LocalizedError {
        case unavailable

        var errorDescription: String? {
            "未能连接到开发板的映屏服务。请确认开发板处于映屏页，并允许 \(AppIdentity.displayName) 访问本地网络。"
        }
    }

    static func prepareReceiver(probe: () async -> Bool, start: () async throws -> Void) async throws {
        if await probe() { return }
        try Task.checkCancellation()
        var startError: Error?
        do {
            try await start()
        } catch {
            startError = error
        }
        // The hotspot can be associated before the receiver answers HTTP.
        for attempt in 0..<3 {
            try Task.checkCancellation()
            if attempt > 0 { try await Task.sleep(for: .milliseconds(300)) }
            if await probe() { return }
        }
        throw startError ?? ReceiverError.unavailable
    }

    static func validate(_ data: Data, response: URLResponse?) -> Bool {
        guard (response as? HTTPURLResponse)?.statusCode == 200,
              let info = try? JSONDecoder().decode(DeviceInfo.self, from: data)
        else { return false }
        return info.device == BoardHotspot.ssid && info.protocolVersion == protocolVersion &&
            info.width == edge && info.height == edge && info.format == "image/jpeg" &&
            info.maxFrameBytes == maxFrameBytes
    }
}

struct DeviceInfo: Decodable {
    let displayed: Int?
    let decodeMicroseconds: Int?
    let scaleMicroseconds: Int?
    let lcdMicroseconds: Int?
    let renderMicroseconds: Int?
    let streamEdge: Int?
    let device: String
    let protocolVersion: Int
    let width: Int
    let height: Int
    let format: String
    let maxFrameBytes: Int
    enum CodingKeys: String, CodingKey {
        case decodeMicroseconds = "decode_us"
        case scaleMicroseconds = "scale_us"
        case lcdMicroseconds = "lcd_us"
        case displayed
        case renderMicroseconds = "render_us"
        case streamEdge = "stream_edge"
        case device, width, height, format
        case protocolVersion = "protocol"
        case maxFrameBytes = "max_frame_bytes"
    }
}
