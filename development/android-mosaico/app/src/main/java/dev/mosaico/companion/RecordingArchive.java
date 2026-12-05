package dev.mosaico.companion;

import android.content.Context;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Locale;
import java.util.regex.Pattern;

final class RecordingArchive {
    private static final int MAX_BYTES = 16 * 1024 * 1024;
    private static final Pattern STAMP = Pattern.compile("[0-9]{4}(?:-[0-9]{2}){5,6}\\.wav");
    private static final Pattern HASH = Pattern.compile("[0-9a-f]{64}");

    private RecordingArchive() {}

    static File directory(Context context) {
        return new File(context.getFilesDir(), "recordings");
    }

    private static boolean validFilename(String name) {
        return name.length() <= 40 && (STAMP.matcher(name).matches() || name.matches("REC_[0-9a-f]{8}\\.wav"));
    }

    static String[] boardRecordings(Context context) throws IOException {
        HttpURLConnection connection = new BoardClient(context).resident("/recordings",5000);
        try {
            BoardClient.requireSuccess(connection);
            org.json.JSONArray rows = new org.json.JSONArray(BoardClient.readSmall(connection,4096));
            if (rows.length() > 32) throw new IOException("无效的录音列表。");
            String[] names = new String[rows.length()];
            for (int i = 0; i < names.length; i++) {
                names[i] = rows.getJSONObject(i).getString("fileName");
                if (!validFilename(names[i])) throw new IOException("无效的录音名称。");
            }
            return names;
        } catch (JSONException e) {
            throw new IOException("无法读取开发板录音列表。",e);
        } finally { connection.disconnect(); }
    }

    static File download(Context context, String file, boolean preview) throws IOException {
        if (!validFilename(file)) throw new IOException("无效的录音名称。");
        BoardClient board = new BoardClient(context);
        HttpURLConnection info = request(board, "info", file, 5000);
        JSONObject metadata;
        int bytes;
        try {
            BoardClient.requireSuccess(info);
            metadata = new JSONObject(BoardClient.readSmall(info, 512));
            bytes = metadata.getInt("bytes");
        } catch (JSONException e) {
            throw new IOException("开发板返回了无效的录音信息。", e);
        } finally {
            info.disconnect();
        }
        String hash = metadata.optString("sha256");
        if (!file.equals(metadata.optString("fileName")) || bytes < 59 || bytes > MAX_BYTES
                || !HASH.matcher(hash).matches()) {
            throw new IOException("开发板返回了无效的录音信息。");
        }
        Path directory = preview ? context.getCacheDir().toPath() : directory(context).toPath();
        Files.createDirectories(directory);
        Path staging = Files.createTempFile(directory, ".recording-", preview ? ".wav" : ".part");
        boolean retainPreview = false;
        try {
            receive(board, file, staging, bytes, hash);
            checkWav(staging, bytes);
            if (preview) {
                retainPreview = true;
                return staging.toFile();
            }
            return publish(directory, staging, metadata.optString("fileName"), hash).toFile();
        } finally {
            if (!retainPreview) Files.deleteIfExists(staging);
        }
    }

    private static HttpURLConnection request(BoardClient board, String resource, String file, int timeout)
            throws IOException {
        return board.resident("/recording/" + resource + "?file=" + file, timeout);
    }

    private static void checkWav(Path file, int size) throws IOException {
        byte[] bytes = new byte[58];
        try (var input = new java.io.DataInputStream(Files.newInputStream(file))) {
            input.readFully(bytes);
        }
        ByteBuffer header = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
        int dataBytes = header.getInt(54);
        if (header.getInt(0) != 0x46464952 || header.getInt(8) != 0x45564157
                || header.getInt(12) != 0x20746d66 || header.getInt(16) != 18
                || header.getShort(20) != 7 || header.getShort(22) != 1
                || header.getInt(24) != 8000 || header.getShort(34) != 8
                || header.getInt(50) != 0x61746164 || dataBytes < 1
                || dataBytes > size - 58 || size - 58 - dataBytes > (dataBytes & 1)) {
            throw new IOException("录音的 WAV 格式无效，请重新导入。");
        }
    }

    static File playable(Context context, File source) throws IOException {
        long length = source.length();
        if (length < 59 || length > MAX_BYTES) throw new IOException("录音的 WAV 格式无效。");
        checkWav(source.toPath(), (int) length);
        Path converted = Files.createTempFile(context.getCacheDir().toPath(), ".playback-", ".wav");
        boolean ready = false;
        try {
            try (var input = new java.io.DataInputStream(Files.newInputStream(source.toPath()));
                    var output = Files.newOutputStream(converted)) {
                byte[] header = new byte[58];
                input.readFully(header);
                int samples = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN).getInt(54);
                int pcmBytes = samples * 2;
                output.write(ByteBuffer.allocate(44).order(ByteOrder.LITTLE_ENDIAN)
                        .putInt(0x46464952).putInt(36 + pcmBytes).putInt(0x45564157)
                        .putInt(0x20746d66).putInt(16).putShort((short) 1).putShort((short) 1)
                        .putInt(8000).putInt(16000).putShort((short) 2).putShort((short) 16)
                        .putInt(0x61746164).putInt(pcmBytes).array());
                byte[] encoded = new byte[8192];
                byte[] pcm = new byte[encoded.length * 2];
                while (samples > 0) {
                    if (Thread.currentThread().isInterrupted()) throw new IOException("试听已取消。");
                    int count = Math.min(samples, encoded.length);
                    input.readFully(encoded, 0, count);
                    for (int i = 0; i < count; ++i) {
                        int value = ~encoded[i] & 0xff;
                        int magnitude = (((value & 15) << 3) + 0x84) << ((value >> 4) & 7);
                        int sample = (value & 128) == 0 ? magnitude - 0x84 : 0x84 - magnitude;
                        pcm[i * 2] = (byte) sample;
                        pcm[i * 2 + 1] = (byte) (sample >> 8);
                    }
                    output.write(pcm, 0, count * 2);
                    samples -= count;
                }
            }
            ready = true;
            return converted.toFile();
        } finally {
            if (!ready) Files.deleteIfExists(converted);
        }
    }

    private static void receive(BoardClient board, String file, Path staging, int bytes, String hash)
            throws IOException {
        HttpURLConnection audio = request(board, "audio", file, 65000);
        try {
            BoardClient.requireSuccess(audio);
            MessageDigest digest = sha256();
            try (InputStream input = audio.getInputStream(); var output = Files.newOutputStream(staging)) {
                byte[] buffer = new byte[32 * 1024];
                int transferred = 0;
                for (int count; (count = input.read(buffer)) != -1;) {
                    if (Thread.currentThread().isInterrupted()) throw new IOException("录音导入已取消。");
                    if (count > bytes - transferred) throw new IOException("录音长度与开发板信息不一致。");
                    output.write(buffer, 0, count);
                    digest.update(buffer, 0, count);
                    transferred += count;
                }
                if (transferred != bytes || !hash.equals(hex(digest.digest()))) {
                    throw new IOException("录音校验失败，请重新导入。");
                }
            }
        } finally {
            audio.disconnect();
        }
    }

    private static synchronized Path publish(Path directory, Path staging, String name, String hash)
            throws IOException {
        String chosen = validFilename(name) ? name : hash + ".wav";
        Path target = directory.resolve(chosen);
        if (Files.exists(target) && hash.equals(fileHash(target))) return target;
        if (Files.exists(target)) {
            String stem = chosen.substring(0, Math.min(19, chosen.length() - 4));
            target = directory.resolve(stem + "-" + hash + ".wav");
            if (Files.exists(target)) {
                if (hash.equals(fileHash(target))) return target;
                throw new IOException("同名录音已存在且内容不同。");
            }
        }
        return Files.move(staging, target, StandardCopyOption.ATOMIC_MOVE);
    }

    private static String fileHash(Path file) throws IOException {
        MessageDigest digest = sha256();
        try (var input = Files.newInputStream(file)) {
            byte[] buffer = new byte[32 * 1024];
            for (int count; (count = input.read(buffer)) != -1;) digest.update(buffer, 0, count);
        }
        return hex(digest.digest());
    }

    private static MessageDigest sha256() {
        try {
            return MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new AssertionError(e);
        }
    }

    private static String hex(byte[] bytes) {
        StringBuilder result = new StringBuilder(bytes.length * 2);
        for (byte value : bytes) result.append(String.format(Locale.ROOT, "%02x", value & 0xff));
        return result.toString();
    }
}
