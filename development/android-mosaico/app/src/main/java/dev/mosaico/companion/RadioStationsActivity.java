package dev.mosaico.companion;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.provider.Settings;
import android.text.InputType;
import android.view.Gravity;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class RadioStationsActivity extends Activity {
    private static final int BACKGROUND = 0xff090a0b;
    private static final int SURFACE = 0xff191b1d;
    private static final int FOREGROUND = 0xfff3f4f2;
    private static final int SECONDARY = 0xffb2b7ba;
    private static final int ACCENT = 0xffff6439;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private RadioStationClient.Catalog snapshot;
    private LinearLayout rows;
    private TextView status;
    private Button refresh, add;
    private boolean busy;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(BACKGROUND);
        LinearLayout content = vertical();
        content.setPadding(dp(20), dp(12), dp(20), dp(20));
        scroll.addView(content);
        addRow(content, button("‹ 返回", this::finish, false));
        TextView title = text("电台管理", 26, FOREGROUND);
        title.setAccessibilityHeading(true);
        addRow(content, title);
        status = text(RadioStationClient.CONNECT, 15, SECONDARY);
        addRow(content, status);
        addRow(content, button("打开 Wi-Fi 设置", this::openSettings, false));
        refresh = button("刷新板上列表", () -> request(null, null), false);
        addRow(content, refresh);
        add = button("添加电台", () -> edit(-1), true);
        addRow(content, add);
        rows = vertical();
        addRow(content, rows);
        SystemBars.setContent(this, scroll);
    }

    @Override protected void onResume() {
        super.onResume();
        request(null, null);
    }

    @Override protected void onDestroy() {
        worker.shutdownNow();
        super.onDestroy();
    }

    private void openSettings() {
        try {
            startActivity(new Intent(Settings.ACTION_WIFI_SETTINGS));
        } catch (ActivityNotFoundException error) {
            status.setText(RadioStationClient.CONNECT);
        }
    }

    private void request(List<RadioStationClient.Station> replacement, String revision) {
        if (busy) return;
        busy = true;
        status.setText(replacement == null ? "正在读取板上列表…" : "正在保存到开发板…");
        render();
        worker.execute(() -> {
            try {
                RadioStationClient.Catalog result = RadioStationClient.fetch(this, replacement, revision);
                finishRequest(result, replacement != null ? "已保存到开发板。"
                        : result.stations().isEmpty() ? "板上暂无电台，可以添加第一个电台。"
                        : "修改会直接保存到开发板。", false);
            } catch (RadioStationClient.Conflict conflict) {
                RadioStationClient.Catalog updated = null;
                try { updated = RadioStationClient.fetch(this, null, null); }
                catch (IOException ignored) { }
                finishRequest(updated, updated == null ? "板上列表已变动，请先刷新。"
                        : "板上列表已变动。已刷新，请核对后重新修改。", false);
            } catch (IOException error) {
                finishRequest(null, error.getMessage(), replacement != null);
            }
        });
    }

    private void finishRequest(RadioStationClient.Catalog result, String message, boolean keepSnapshot) {
        runOnUiThread(() -> {
            if (isDestroyed()) return;
            if (!keepSnapshot) snapshot = result;
            busy = false;
            status.setText(message);
            render();
        });
    }

    private void render() {
        refresh.setEnabled(!busy);
        add.setEnabled(!busy && snapshot != null && snapshot.stations().size() < RadioStationClient.LIMIT);
        add.setAlpha(add.isEnabled() ? 1f : 0.55f);
        rows.removeAllViews();
        if (snapshot == null) return;
        for (int index = 0; index < snapshot.stations().size(); index++) {
            int selected = index;
            RadioStationClient.Station station = snapshot.stations().get(index);
            Button row = button(station.name() + "\n" + station.address(), () -> edit(selected), false);
            row.setEnabled(!busy);
            row.setContentDescription(station.name() + "，修改或删除");
            addRow(rows, row);
        }
    }

    private void edit(int index) {
        if (busy || snapshot == null) return;
        RadioStationClient.Catalog original = snapshot;
        RadioStationClient.Station entry = index < 0 ? null : original.stations().get(index);
        LinearLayout form = vertical();
        form.setPadding(dp(22), dp(8), dp(22), 0);
        EditText name = new EditText(this);
        name.setHint("电台名称");
        name.setSingleLine(true);
        EditText address = new EditText(this);
        address.setHint("https://");
        address.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
        address.setSingleLine(true);
        if (entry != null) {
            name.setText(entry.name());
            address.setText(entry.address());
        }
        addRow(form, name);
        addRow(form, address);
        AlertDialog.Builder dialog = new AlertDialog.Builder(this)
                .setTitle(entry == null ? "添加电台" : "编辑电台")
                .setMessage("支持 HTTPS MP3 直链和兼容的 .m3u8 直播地址。")
                .setView(form).setNegativeButton("取消", null).setPositiveButton("保存", null);
        if (entry != null) dialog.setNeutralButton("删除", (window, which) -> {
            new AlertDialog.Builder(this).setTitle("删除「" + entry.name() + "」？")
                    .setNegativeButton("取消", null).setPositiveButton("删除", (confirmation, action) -> {
                        List<RadioStationClient.Station> stations = new ArrayList<>(original.stations());
                        stations.remove(index);
                        request(stations, original.revision());
                    }).show();
        });
        AlertDialog alert = dialog.show();
        alert.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(view -> {
            RadioStationClient.Station changed = RadioStationClient.station(
                    name.getText().toString().trim(), address.getText().toString().trim());
            if (changed == null) {
                address.setError("请输入电台名称和有效的 HTTPS 直播直链。");
                return;
            }
            List<RadioStationClient.Station> stations = new ArrayList<>(original.stations());
            if (index < 0) stations.add(changed);
            else stations.set(index, changed);
            alert.dismiss();
            request(stations, original.revision());
        });
    }

    private LinearLayout vertical() {
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        return layout;
    }

    private void addRow(LinearLayout column, android.view.View view) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.bottomMargin = dp(10);
        column.addView(view, params);
    }

    private Button button(String label, Runnable handler, boolean accent) {
        Button button = new Button(this);
        button.setText(label);
        button.setAllCaps(false);
        button.setTextSize(16);
        button.setMinHeight(dp(48));
        button.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        button.setPadding(dp(14), dp(6), dp(14), dp(6));
        button.setTextColor(accent ? BACKGROUND : FOREGROUND);
        GradientDrawable background = new GradientDrawable();
        background.setColor(accent ? ACCENT : SURFACE);
        background.setCornerRadius(dp(12));
        button.setBackground(background);
        button.setOnClickListener(view -> handler.run());
        return button;
    }

    private TextView text(String label, int size, int color) {
        TextView view = new TextView(this);
        view.setText(label);
        view.setTextSize(size);
        view.setTextColor(color);
        return view;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
