import AVFoundation
import CoreMedia
import Speech

struct RecordingTranscript: Codable, Sendable {
    struct Segment: Codable, Sendable {
        let startMs: Int
        let endMs: Int
        let text: String
    }

    let segments: [Segment]

    var text: String {
        segments.map(\.text).joined(separator: " ")
    }
}

enum RecordingIntelligenceError: LocalizedError {
    case unsupportedSpeech
    case noSpeech

    var errorDescription: String? {
        switch self {
        case .unsupportedSpeech: return "此 iPhone 暂不支持所选语言的本地转写。"
        case .noSpeech: return "这段录音中没有识别到可转写的语音。"
        }
    }
}

@available(iOS 26.0, macOS 26.0, *)
enum RecordingIntelligence {
    static func transcribe(_ url: URL, locale: Locale) async throws -> String {
        try await timedTranscript(url, locale: locale).text
    }

    static func timedTranscript(_ url: URL, locale: Locale) async throws -> RecordingTranscript {
        guard SpeechTranscriber.isAvailable,
              let supported = await SpeechTranscriber.supportedLocale(equivalentTo: locale) else {
            throw RecordingIntelligenceError.unsupportedSpeech
        }
        let file = try AVAudioFile(forReading: url)
        let transcriber = SpeechTranscriber(locale: supported, preset: .transcription)
        if let download = try await AssetInventory.assetInstallationRequest(supporting: [transcriber]) {
            try await download.downloadAndInstall()
        }

        let analyzer = SpeechAnalyzer(modules: [transcriber])
        async let transcript: RecordingTranscript = collect(transcriber)
        do {
            try await analyzer.start(inputAudioFile: file, finishAfterFile: true)
            let result = try await transcript
            guard !result.segments.isEmpty else { throw RecordingIntelligenceError.noSpeech }
            return result
        } catch {
            await analyzer.cancelAndFinishNow()
            throw error
        }
    }

    private static func collect(_ transcriber: SpeechTranscriber) async throws -> RecordingTranscript {
        var segments: [RecordingTranscript.Segment] = []
        for try await result in transcriber.results where result.isFinal {
            try Task.checkCancellation()
            let text = String(result.text.characters).trimmingCharacters(in: .whitespacesAndNewlines)
            let start = result.range.start.seconds
            let end = result.range.end.seconds
            guard !text.isEmpty, start.isFinite, end.isFinite, start >= 0, end > start,
                  end < Double(Int32.max) / 1_000 else { continue }
            segments.append(.init(startMs: Int((start * 1_000).rounded(.down)),
                                  endMs: Int((end * 1_000).rounded(.up)), text: text))
        }
        return RecordingTranscript(segments: segments.sorted { $0.startMs < $1.startMs })
    }
}
