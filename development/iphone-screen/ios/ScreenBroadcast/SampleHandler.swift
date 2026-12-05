import ReplayKit
import CoreImage
import ImageIO
import UniformTypeIdentifiers
import os

/* ReplayKit owns screen capture after explicit system consent. The containing
 * app may suspend; capture, JPEG encoding and transport all live in this extension.
 * No microphone/app-audio samples are processed or transmitted. */
final class SampleHandler: RPBroadcastSampleHandler {
    private let lock = NSLock()
    private let encodingQueue = DispatchQueue(label: "mosaico.encode")
    private let context = CIContext(options: [.cacheIntermediates: false])
    private let colorSpace = CGColorSpaceCreateDeviceRGB()
    private let session = ScreenConfig.session()
    private let performanceLog = Logger(subsystem: Bundle.main.bundleIdentifier ?? "com.timwangjp.mosaico.broadcast", category: "performance")
    private var deliveredFrames = 0
    private var measurementStart = ProcessInfo.processInfo.systemUptime
    private var streamEdge = ScreenConfig.edge
    private var scaleMode = "fit"
    private var active = false
    private var ready = false
    private var startup: Task<Void, Never>?
    private var paused = false
    private var busy = false
    private var nextFrameTime: TimeInterval = 0
    private var consecutiveFailures = 0

    override func broadcastStarted(withSetupInfo setupInfo: [String: NSObject]?) {
        lock.lock()
        active = true
        startup = Task { [weak self] in
            guard let self else { return }
            do {
                try await ScreenConfig.prepareReceiver(
                    probe: { await self.probeReceiver() },
                    start: { try await BoardHotspot.perform("mirror") }
                )
                self.markReceiverReady()
            } catch {
                guard !Task.isCancelled else { return }
                self.performanceLog.error("Receiver startup failed: \(error.localizedDescription, privacy: .public)")
                self.stopWithError(error.localizedDescription)
            }
        }
        lock.unlock()
    }

    private func probeReceiver() async -> Bool {
        do {
            let (data, response) = try await session.data(for: URLRequest(
                url: BoardHotspot.baseURL.appendingPathComponent("info"), timeoutInterval: 2))
            guard ScreenConfig.validate(data, response: response) else { return false }
            let info = try? JSONDecoder().decode(DeviceInfo.self, from: data)
            configureReceiver(info?.streamEdge, response: response)
            return true
        } catch {
            performanceLog.debug("Receiver info request failed: \(error.localizedDescription, privacy: .public)")
            return false
        }
    }

    private func configureReceiver(_ edge: Int?, response: URLResponse) {
        if let edge, [240, 480].contains(edge) {
            lock.lock(); streamEdge = edge; lock.unlock()
        }
        updateScale(response)
    }

    private func markReceiverReady() {
        lock.lock()
        let wasActive = active
        if wasActive { ready = true }
        startup = nil
        lock.unlock()
        if wasActive { performanceLog.info("Receiver ready for frames") }
    }

    override func broadcastPaused() {
        lock.lock(); paused = true; lock.unlock()
    }

    override func broadcastResumed() {
        lock.lock(); paused = false; lock.unlock()
    }

    override func broadcastFinished() {
        lock.lock()
        let wasReady = ready
        let pending = startup
        active = false
        ready = false
        startup = nil
        lock.unlock()
        pending?.cancel()
        session.invalidateAndCancel()
        if wasReady { Task { try? await BoardHotspot.perform("mirror-stop") } }
    }

    override func processSampleBuffer(_ sampleBuffer: CMSampleBuffer,
                                      with sampleBufferType: RPSampleBufferType) {
        guard sampleBufferType == .video else { return }
        let now = ProcessInfo.processInfo.systemUptime
        lock.lock()
        guard active && ready && !paused && !busy && now + 0.002 >= nextFrameTime else {
            lock.unlock(); return
        }
        busy = true
        nextFrameTime = now + 1 / ScreenConfig.fps
        lock.unlock()
        // Only one retained sample and one request may exist. New capture
        // samples are discarded while encoding or awaiting receiver acceptance.
        encodingQueue.async { [weak self] in
            guard let self else { return }
            autoreleasepool { self.encodeAndSend(sampleBuffer) }
        }
    }

    private func encodeAndSend(_ buffer: CMSampleBuffer) {
        lock.lock()
        let shouldSend = active && !paused
        lock.unlock()
        guard shouldSend else { releaseFrame(success: true); return }
        guard let jpeg = makeJPEG(buffer), jpeg.count <= ScreenConfig.maxFrameBytes else {
            releaseFrame(success: false); return
        }
        var request = URLRequest(url: BoardHotspot.baseURL.appendingPathComponent("frame"))
        request.httpMethod = "POST"
        request.setValue("image/jpeg", forHTTPHeaderField: "Content-Type")
        request.setValue("no-store", forHTTPHeaderField: "Cache-Control")
        session.uploadTask(with: request, from: jpeg) { [weak self] data, response, error in
            let success = error == nil && (response as? HTTPURLResponse)?.statusCode == 200 &&
                (data == Data("displayed".utf8) || data == Data("queued".utf8))
            if success { self?.updateScale(response) }
            self?.releaseFrame(success: success)
        }.resume()
    }

    private func makeJPEG(_ buffer: CMSampleBuffer) -> Data? {
        guard let pixelBuffer = CMSampleBufferGetImageBuffer(buffer) else { return nil }
        var image = CIImage(cvPixelBuffer: pixelBuffer)
        if let value = CMGetAttachment(buffer, key: RPVideoSampleOrientationKey as CFString,
                                       attachmentModeOut: nil) as? NSNumber,
           let orientation = CGImagePropertyOrientation(rawValue: value.uint32Value) {
            image = image.oriented(orientation)
        }
        let extent = image.extent
        guard extent.width > 0, extent.height > 0, !extent.isInfinite else { return nil }
        lock.lock()
        let edge = CGFloat(streamEdge)
        let mode = scaleMode
        lock.unlock()
        let fit = min(edge / extent.width, edge / extent.height)
        let scale: CGFloat
        switch mode {
        case "fill": scale = max(edge / extent.width, edge / extent.height)
        case "zoom": scale = fit * 1.5
        default: scale = fit
        }
        image = image.transformed(by: CGAffineTransform(translationX: -extent.minX, y: -extent.minY))
            .transformed(by: CGAffineTransform(scaleX: scale, y: scale))
        // Core Image's origin is bottom-left. Allocate most vertical crop to
        // the bottom controls, preserving more of the upper camera viewfinder.
        // Keep the normal center when there is no vertical overflow (landscape).
        let bottomCropFraction: CGFloat = mode == "zoom" && image.extent.height > edge
            ? CGFloat(ScreenConfig.firstZoomBottomCropFraction) : 0.5
        image = image.transformed(by: CGAffineTransform(
            translationX: (edge - image.extent.width) / 2,
            y: (edge - image.extent.height) * bottomCropFraction))
        let canvas = CGRect(x: 0, y: 0, width: edge, height: edge)
        image = image.composited(over: CIImage(color: .black).cropped(to: canvas))
        guard let cg = context.createCGImage(image, from: canvas,
                                             format: .RGBA8, colorSpace: colorSpace) else { return nil }
        // Hardware decoder accepts baseline JPEG. Explicitly disable progressive encoding.
        let output = NSMutableData()
        guard let destination = CGImageDestinationCreateWithData(
            output, UTType.jpeg.identifier as CFString, 1, nil) else { return nil }
        let properties: [CFString: Any] = [
            kCGImageDestinationLossyCompressionQuality: 0.50,
            kCGImagePropertyJFIFDictionary: [kCGImagePropertyJFIFIsProgressive: false]
        ]
        CGImageDestinationAddImage(destination, cg, properties as CFDictionary)
        guard CGImageDestinationFinalize(destination) else { return nil }
        return output as Data
    }

    private func updateScale(_ response: URLResponse?) {
        guard let mode = (response as? HTTPURLResponse)?.value(forHTTPHeaderField: "X-Mosaico-Scale"),
              ["fit", "zoom", "fill"].contains(mode) else { return }
        lock.lock(); scaleMode = mode; lock.unlock()
    }

    private func releaseFrame(success: Bool) {
        lock.lock()
        busy = false
        consecutiveFailures = success ? 0 : consecutiveFailures + 1
        if success { deliveredFrames += 1 }
        let now = ProcessInfo.processInfo.systemUptime
        let elapsed = now - measurementStart
        if elapsed >= 5 {
            let fps = Double(deliveredFrames) / elapsed
            performanceLog.info("Receiver accepted fps: \(fps, privacy: .public)")
            deliveredFrames = 0
            measurementStart = now
        }
        let shouldStop = active && consecutiveFailures >= 5
        if !success { nextFrameTime = ProcessInfo.processInfo.systemUptime + 1 }
        lock.unlock()
        if shouldStop {
            performanceLog.error("Receiver stopped after five consecutive frame failures")
            stopWithError("画面传输失败。请检查开发板与 Wi-Fi，再重新开始分享。")
        }
    }

    private func stopWithError(_ message: String) {
        lock.lock()
        let wasActive = active
        active = false
        ready = false
        lock.unlock()
        guard wasActive else { return }
        session.invalidateAndCancel()
        finishBroadcastWithError(NSError(domain: "MosaicoScreen", code: 1,
            userInfo: [NSLocalizedDescriptionKey: message]))
    }
}
