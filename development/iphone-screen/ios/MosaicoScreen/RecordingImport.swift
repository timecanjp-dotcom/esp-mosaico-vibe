import AVFoundation
import CryptoKit
import Foundation

enum RecordingImportError: LocalizedError {
    case invalidMetadata
    case invalidFile
    case checksumMismatch

    var errorDescription: String? {
        switch self {
        case .invalidMetadata: return "录音的文件大小或校验信息无效。"
        case .invalidFile: return "录音文件不完整，或音频格式不受支持。"
        case .checksumMismatch: return "录音校验失败，请重新导入。"
        }
    }
}

struct RecordingImport {
    // A recording cannot exceed the development board's total flash capacity.
    static let validByteCounts = 59...(16 * 1_024 * 1_024)
    static let maximumDurationMs = (validByteCounts.upperBound - 58) / 8
    private static let archiveLock = NSLock()

    // The caller owns the download's temporary file.
    static func save(_ source: URL, in directory: URL,
                     expectedBytes: Int, expectedSHA256: String, fileName: String? = nil) throws -> URL {
        archiveLock.lock()
        defer { archiveLock.unlock() }
        guard validByteCounts.contains(expectedBytes),
              expectedSHA256.utf8.count == 64,
              expectedSHA256.utf8.allSatisfy({ (48...57).contains($0) || (97...102).contains($0) }) else {
            throw RecordingImportError.invalidMetadata
        }

        let manager = FileManager.default
        try manager.createDirectory(at: directory, withIntermediateDirectories: true)
        let staging = directory.appendingPathComponent(".\(UUID().uuidString).wav")
        defer { try? manager.removeItem(at: staging) }
        try manager.copyItem(at: source, to: staging)
        guard try verified(staging, expectedBytes: expectedBytes, expectedSHA256: expectedSHA256) else {
            throw RecordingImportError.checksumMismatch
        }
        let audio = try AVAudioFile(forReading: staging)
        guard audio.fileFormat.sampleRate == 8_000, audio.fileFormat.channelCount == 1,
              audio.fileFormat.streamDescription.pointee.mFormatID == kAudioFormatULaw,
              audio.length == AVAudioFramePosition(expectedBytes - 58) else {
            throw RecordingImportError.invalidFile
        }

        let legacy = directory.appendingPathComponent(expectedSHA256).appendingPathExtension("wav")
        if manager.fileExists(atPath: legacy.path) {
            guard try verified(legacy, expectedBytes: expectedBytes, expectedSHA256: expectedSHA256) else {
                throw RecordingImportError.checksumMismatch
            }
            return legacy
        }
        guard let name = timestampStem(fileName) else {
            return try publish(staging, to: legacy, bytes: expectedBytes, sha256: expectedSHA256)
        }

        let base = String(name.prefix(19))
        let alternatives = [base] + (2...99).map { base + String(format: "-%02d", $0) }
        var available: URL?
        for stem in [name] + alternatives.filter({ $0 != name }) {
            let destination = directory.appendingPathComponent(stem).appendingPathExtension("wav")
            if manager.fileExists(atPath: destination.path) {
                if try verified(destination, expectedBytes: expectedBytes, expectedSHA256: expectedSHA256) {
                    return destination
                }
            } else if available == nil {
                available = destination
            }
        }
        guard let available else { throw CocoaError(.fileWriteFileExists) }
        return try publish(staging, to: available, bytes: expectedBytes, sha256: expectedSHA256)
    }

    static func transcriptURL(for recording: URL) -> URL {
        recording.appendingPathExtension("transcript.json")
    }

    static func removeSavedRecording(_ recording: URL) throws {
        archiveLock.lock()
        defer { archiveLock.unlock() }
        let manager = FileManager.default
        let transcript = transcriptURL(for: recording)
        let stagedTranscript = recording.deletingLastPathComponent().appendingPathComponent(".\(UUID().uuidString)")
        let hasTranscript = manager.fileExists(atPath: transcript.path)
        if hasTranscript {
            try manager.moveItem(at: transcript, to: stagedTranscript)
        }
        do {
            try manager.removeItem(at: recording)
        } catch {
            if hasTranscript { try manager.moveItem(at: stagedTranscript, to: transcript) }
            throw error
        }
        if hasTranscript { try? manager.removeItem(at: stagedTranscript) }
    }

    static func timestampStem(_ fileName: String?) -> String? {
        guard let fileName,
              fileName.range(of: #"\A[0-9]{4}(?:-[0-9]{2}){5,6}\.wav\z"#,
                             options: .regularExpression) != nil else { return nil }
        return String(fileName.dropLast(4))
    }

    private static func publish(_ staging: URL, to destination: URL, bytes: Int, sha256: String) throws -> URL {
        do {
            try FileManager.default.moveItem(at: staging, to: destination)
        } catch let error as CocoaError where error.code == .fileWriteFileExists {
            guard try verified(destination, expectedBytes: bytes, expectedSHA256: sha256) else {
                throw RecordingImportError.checksumMismatch
            }
        }
        return destination
    }

    private static func verified(_ url: URL, expectedBytes: Int, expectedSHA256: String) throws -> Bool {
        let input = try FileHandle(forReadingFrom: url)
        defer { try? input.close() }
        guard try input.seekToEnd() == UInt64(expectedBytes) else { return false }
        try input.seek(toOffset: 0)

        var hash = SHA256()
        var bytesRead = 0
        while let block = try input.read(upToCount: 64 * 1024), !block.isEmpty {
            bytesRead += block.count
            guard bytesRead <= expectedBytes else { return false }
            hash.update(data: block)
        }
        let digest = hash.finalize().map { String(format: "%02x", $0) }.joined()
        return bytesRead == expectedBytes && digest == expectedSHA256
    }
}
