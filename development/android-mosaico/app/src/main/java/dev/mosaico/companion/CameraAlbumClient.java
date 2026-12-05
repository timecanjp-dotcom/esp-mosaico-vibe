package dev.mosaico.companion;

import android.content.Context;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.net.HttpURLConnection;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

final class CameraAlbumClient {
    record Page(List<Long> ids, long next) {}
    private static final String SESSION_PATH = "/photos/session";
    static final String CONNECT = "连接 Mosaico-Screen 后刷新开发板照片。";
    private final BoardClient board;
    private final String base;

    CameraAlbumClient(Context context) throws IOException {
        board = new BoardClient(context);
        HttpURLConnection connection = board.resident(SESSION_PATH, 5000);
        try {
            verify(connection, "application/json");
            JSONObject value = new JSONObject(BoardClient.readSmall(connection, 256));
            base = value.getString("path");
            if (value.getInt("protocol") != 1 || !base.matches("/s/[a-f0-9]{32}/")) {
                throw new IOException(CONNECT);
            }
        } catch (JSONException error) {
            throw new IOException(CONNECT, error);
        } finally {
            connection.disconnect();
        }
    }

    Page page(long before) throws IOException {
        HttpURLConnection connection = board.resident(base + "list" + (before == 0 ? "" : "/" + before), 5000);
        try {
            verify(connection, "application/json");
            JSONObject value = new JSONObject(BoardClient.readSmall(connection, 768));
            JSONArray rows = value.getJSONArray("ids");
            long next = value.getLong("next");
            if (rows.length() > 24) throw new IOException("无效的照片列表");
            List<Long> ids = new ArrayList<>();
            long previous = before == 0 ? 0x1_0000_0000L : before;
            for (int i = 0; i < rows.length(); i++) {
                long id = rows.getLong(i);
                if (id <= 0 || id >= previous) throw new IOException("无效的照片编号");
                ids.add(id);
                previous = id;
            }
            if (next != 0 && (rows.length() != 24 || next != previous)) {
                throw new IOException("无效的下一页编号");
            }
            return new Page(ids, next);
        } catch (JSONException error) {
            throw new IOException("开发板返回的照片列表无法读取。", error);
        } finally {
            connection.disconnect();
        }
    }

    static String filename(long id) {
        return String.format(Locale.ROOT, "IMG_%08d.jpg", id);
    }

    byte[] jpeg(long id) throws IOException {
        return namedJpeg(id).data();
    }

    record Photo(byte[] data, String filename) {}

    Photo namedJpeg(long id) throws IOException {
        int max = 262144;
        String path = base + "download/" + filename(id);
        HttpURLConnection connection = board.resident(path, 5000);
        try {
            verify(connection, "image/jpeg");
            if (connection.getContentLength() > max) throw new IOException("照片大小超出上限。");
            try (var input = connection.getInputStream(); var output = new ByteArrayOutputStream()) {
                byte[] chunk = new byte[2048];
                for (int size; (size = input.read(chunk)) != -1;) {
                    if (output.size() + size > max) throw new IOException("照片大小超出上限。");
                    output.write(chunk, 0, size);
                }
                byte[] data = output.toByteArray();
                int size = data.length;
                if (size < 4 || data[0] != (byte) 0xff || data[1] != (byte) 0xd8
                        || data[size - 2] != (byte) 0xff || data[size - 1] != (byte) 0xd9) {
                    throw new IOException("收到的照片不完整。");
                }
                String name = filename(id);
                String disposition = connection.getHeaderField("Content-Disposition");
                String prefix = "attachment; filename=\"";
                if (disposition != null && disposition.startsWith(prefix) && disposition.endsWith("\"")) {
                    String candidate = disposition.substring(prefix.length(), disposition.length() - 1);
                    if (candidate.matches("[0-9]{4}(?:-[0-9]{2}){5}(?:-[0-9]{2})?\\.jpg")) name = candidate;
                }
                return new Photo(data, name);
            }
        } finally {
            connection.disconnect();
        }
    }

    private static void verify(HttpURLConnection connection, String type) throws IOException {
        if (connection.getResponseCode() != 200 || !type.equals(connection.getContentType())) {
            throw new IOException("照片服务不可用。");
        }
    }
}
