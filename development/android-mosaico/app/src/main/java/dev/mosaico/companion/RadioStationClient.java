package dev.mosaico.companion;

import android.content.Context;

import java.io.IOException;
import java.net.HttpURLConnection;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

final class RadioStationClient {
    record Station(String name, String address) {}
    record Catalog(String revision, List<Station> stations) {}
    static final int LIMIT = 16;
    static final String CONNECT = "连接 Mosaico-Screen 后刷新开发板电台。";
    private static final String HEADER = "mosaico-radio-v1\n";
    private static final int MAX_BYTES = HEADER.length() + LIMIT * (61 + 256);

    static Station station(String name, String address) {
        if (name.isEmpty() || name.startsWith(" ") || name.endsWith(" ")
                || name.getBytes(StandardCharsets.UTF_8).length > 60
                || name.codePoints().anyMatch(c -> c < 32 || c == 127)
                || !address.startsWith("https://") || address.length() > 255
                || address.chars().anyMatch(c -> c < 33 || c >= 127 || c == 92 || c == 35)) return null;
        try {
            URI uri = URI.create(address);
            if (uri.getHost() == null || uri.getRawUserInfo() != null || uri.getRawPath().isEmpty()) return null;
        } catch (IllegalArgumentException error) {
            return null;
        }
        return new Station(name, address);
    }

    static Catalog fetch(Context context, List<Station> stations, String revision) throws IOException {
        HttpURLConnection connection;
        try {
            connection = new BoardClient(context).resident("/radio/stations", 4000);
        } catch (IOException error) {
            throw new IOException(CONNECT, error);
        }
        try {
            if (stations != null) {
                connection.setRequestMethod("PUT");
                connection.setRequestProperty("X-Mosaico-Radio", "1");
                connection.setRequestProperty("If-Match", revision);
                connection.setRequestProperty("Content-Type", "text/plain; charset=utf-8");
                StringBuilder text = new StringBuilder(HEADER);
                for (Station station : stations) text.append(station.name()).append('\t').append(station.address()).append('\n');
                byte[] payload = text.toString().getBytes(StandardCharsets.UTF_8);
                connection.setDoOutput(true);
                connection.setFixedLengthStreamingMode(payload.length);
                try (var stream = connection.getOutputStream()) { stream.write(payload); }
            }
            int status = connection.getResponseCode();
            if (!"1".equals(connection.getHeaderField("X-Mosaico-Radio"))) throw new IOException(CONNECT);
            if (status == 412) throw new Conflict();
            if (status == 400) throw new IOException("电台名称或地址格式有误。请使用 HTTPS 直播直链。");
            if (status != 200) throw new IOException("开发板未能保存这次修改，请重试。");
            String tag = connection.getHeaderField("ETag");
            if (tag == null || !tag.matches("\"[a-f0-9]{8}\"")) throw new IOException("板上电台列表格式无法读取。");
            return decode(BoardClient.readSmall(connection, MAX_BYTES), tag);
        } catch (java.net.SocketException | java.net.SocketTimeoutException error) {
            throw new IOException(stations == null ? CONNECT : "未收到保存确认，请刷新板上列表核对。", error);
        } finally {
            connection.disconnect();
        }
    }

    private static Catalog decode(String text, String tag) throws IOException {
        if (!text.startsWith(HEADER) || !text.endsWith("\n")) throw new IOException("板上电台列表格式无法读取。");
        String rows = text.substring(HEADER.length());
        List<Station> list = new ArrayList<>();
        if (!rows.isEmpty()) for (String row : rows.substring(0, rows.length() - 1).split("\n", -1)) {
            String[] pair = row.split("\t", -1);
            Station entry = pair.length == 2 ? station(pair[0], pair[1]) : null;
            if (entry == null || list.size() == LIMIT) throw new IOException("板上电台列表格式无法读取。");
            list.add(entry);
        }
        return new Catalog(tag, List.copyOf(list));
    }

    static final class Conflict extends IOException {}
}
