package dev.mosaico.companion;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.Proxy;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

final class BoardClient {
    static final String CONNECT_HINT = "请连接开发板热点 Mosaico-Screen。";
    static final int LIMIT = 262_144;
    private static final byte[] HOST = {(byte) 192, (byte) 168, 4, 1};
    private final Network network;

    record Screen(int edge, String scale) {}

    BoardClient(Context context) throws IOException {
        ConnectivityManager manager = context.getSystemService(ConnectivityManager.class);
        for (Network candidate : manager.getAllNetworks()) {
            NetworkCapabilities caps = manager.getNetworkCapabilities(candidate);
            LinkProperties link = manager.getLinkProperties(candidate);
            if (caps == null || !caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) || link == null) {
                continue;
            }
            for (LinkAddress address : link.getLinkAddresses()) {
                if (isBoardSubnet(address)) {
                    network = candidate;
                    return;
                }
            }
        }
        throw new IOException(CONNECT_HINT);
    }

    private static boolean isBoardSubnet(LinkAddress link) {
        byte[] address = link.getAddress().getAddress();
        int prefix = link.getPrefixLength();
        if (address.length != HOST.length || prefix < 1 || prefix > 32 || Arrays.equals(address, HOST)) {
            return false;
        }
        for (int index = 0; index < prefix; index++) {
            int mask = 0x80 >>> (index % 8);
            if ((address[index / 8] & mask) != (HOST[index / 8] & mask)) return false;
        }
        return true;
    }

    HttpURLConnection request(String path, int timeout, String code) throws IOException {
        return request(path, timeout, code, 8080);
    }

    HttpURLConnection resident(String path, int timeout) throws IOException {
        return request(path, timeout, null, 8081);
    }

    private HttpURLConnection request(String path, int timeout, String code, int port) throws IOException {
        URL url = new URL("http", "192.168.4.1", port, path);
        HttpURLConnection connection = (HttpURLConnection) network.openConnection(url, Proxy.NO_PROXY);
        connection.setConnectTimeout(Math.min(timeout, 3000));
        connection.setReadTimeout(timeout);
        connection.setInstanceFollowRedirects(false);
        connection.setUseCaches(false);
        connection.setRequestProperty("Cache-Control", "no-store");
        if (code != null) connection.setRequestProperty("X-Mosaico-Code", code);
        return connection;
    }

    void perform(String action) throws IOException {
        HttpURLConnection command = resident("/control/action", 3000);
        long id;
        try {
            byte[] body = action.getBytes(StandardCharsets.UTF_8);
            command.setRequestMethod("POST");
            command.setRequestProperty("X-Mosaico-Remote", "1");
            command.setDoOutput(true);
            command.setFixedLengthStreamingMode(body.length);
            try (var output = command.getOutputStream()) { output.write(body); }
            if (command.getResponseCode() == 409) throw new IOException("开发板正在处理其他操作。");
            requireSuccess(command);
            id = new JSONObject(readSmall(command, 64)).getLong("id");
            if (id < 1 || id > 0xffffffffL) throw new IOException("开发板返回无效操作编号。");
        } catch (JSONException e) {
            throw new IOException("开发板返回无效操作编号。", e);
        } finally { command.disconnect(); }
        for (int attempt = 0; attempt < 24; attempt++) {
            HttpURLConnection result = resident("/control/result?id=" + id, 3000);
            String outcome;
            try {
                result.setRequestProperty("X-Mosaico-Remote", "1");
                requireSuccess(result);
                outcome = readSmall(result, 32);
            } finally { result.disconnect(); }
            if (outcome.equals("done")) return;
            if (outcome.equals("busy")) throw new IOException("开发板正在录音或处理其他操作，请完成后再切换。");
            if (!outcome.equals("pending")) break;
            try { Thread.sleep(250); }
            catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new IOException("操作已取消。", e);
            }
        }
        throw new IOException("开发板未确认操作完成。");
    }

    Screen screenInfo() throws IOException {
        HttpURLConnection connection = request("/info", 3000, null);
        try {
            requireSuccess(connection);
            JSONObject info = new JSONObject(readSmall(connection, 4096));
            if (!info.getString("device").equals("Mosaico-Screen") || info.getInt("protocol") != 1
                    || info.getInt("width") != 480 || info.getInt("height") != 480
                    || !info.getString("format").equals("image/jpeg")
                    || info.getInt("max_frame_bytes") != LIMIT) {
                throw new IOException("开发板返回了不兼容的投屏信息。");
            }
            int edge = info.optInt("stream_edge", 480) == 240 ? 240 : 480;
            return new Screen(edge, scaleFrom(connection, "fit"));
        } catch (JSONException e) {
            throw new IOException("开发板返回了不兼容的投屏信息。", e);
        } finally {
            connection.disconnect();
        }
    }

    String sendFrame(byte[] jpeg, String scale) throws IOException {
        if (jpeg.length < 1 || jpeg.length > LIMIT) throw new IOException("画面超出开发板接收上限。");
        HttpURLConnection connection = request("/frame", 3000, null);
        try {
            connection.setRequestMethod("POST");
            connection.setRequestProperty("Content-Type", "image/jpeg");
            connection.setDoOutput(true);
            connection.setFixedLengthStreamingMode(jpeg.length);
            try (var output = connection.getOutputStream()) {
                output.write(jpeg);
            }
            requireSuccess(connection);
            String receipt = readSmall(connection, 64);
            if (!receipt.equals("displayed") && !receipt.equals("queued")) {
                throw new IOException("开发板没有确认接收画面。");
            }
            return scaleFrom(connection, scale);
        } finally {
            connection.disconnect();
        }
    }

    static void requireSuccess(HttpURLConnection connection) throws IOException {
        int status = connection.getResponseCode();
        if (status == 403) throw new IOException("连接码已失效或输入有误，请核对开发板屏幕。");
        if (status != 200) throw new IOException(CONNECT_HINT);
    }

    static String readSmall(HttpURLConnection connection, int limit) throws IOException {
        try (InputStream input = connection.getInputStream();
             ByteArrayOutputStream output = new ByteArrayOutputStream()) {
            byte[] chunk = new byte[512];
            for (int size; (size = input.read(chunk)) != -1;) {
                if (output.size() + size > limit) throw new IOException("开发板响应超出预期大小。");
                output.write(chunk, 0, size);
            }
            return output.toString(StandardCharsets.UTF_8.name());
        }
    }

    private static String scaleFrom(HttpURLConnection connection, String fallback) {
        String value = connection.getHeaderField("X-Mosaico-Scale");
        if ("fit".equals(value) || "zoom".equals(value) || "fill".equals(value)) return value;
        return fallback;
    }
}
