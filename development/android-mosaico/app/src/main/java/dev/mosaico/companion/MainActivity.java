package dev.mosaico.companion;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.media.MediaPlayer;
import android.media.projection.MediaProjectionManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.MediaStore;
import android.provider.Settings;
import android.text.InputType;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.widget.ImageButton;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.Comparator;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class MainActivity extends Activity {
    private enum Page { HOME, SCREEN, RECORDINGS, CAMERA, ABOUT, PRIVACY }
    private static final int SHARE_SCREEN = 1;
    private static final int EXPORT_WAV = 2;
    private static final int OPEN_CAMERA_ALBUM = 3;
    private static final Uri PRIVACY_POLICY_URL = Uri.parse("https://privacy.timecan.cn/");
    private static final int BACKGROUND = 0xff090a0b;
    private static final int SURFACE = 0xff191b1d;
    private static final int FOREGROUND = 0xfff3f4f2;
    private static final int SECONDARY = 0xffb2b7ba;
    private static final int ACCENT = 0xffff6439;

    private final ExecutorService io = Executors.newSingleThreadExecutor();
    private Page page = Page.HOME;
    private LinearLayout content;
    private Button primary;
    private TextView status;
    private boolean importing;
    private File exporting;
    private String recordingStatus = "";
    private String[] boardRecordings = {};
    private final Set<String> selectedRecordings = new LinkedHashSet<>();
    private boolean selectingRecordings, boardRecording, playerReady, refreshAfterWifi;
    private LinearLayout recordingRows, recordingPreview;
    private Button refreshRecordings, selectRecordings, downloadRecordings;
    private ImageButton playback;
    private File temporaryPreview;
    private MediaPlayer recordingPlayer;

    private final BroadcastReceiver projectionUpdate = new BroadcastReceiver() {
        @Override public void onReceive(Context context, Intent intent) {
            updatePageStatus();
        }
    };

    @Override
    protected void onCreate(Bundle previous) {
        super.onCreate(previous);
        if (previous != null) {
            page = Page.valueOf(previous.getString("page", Page.HOME.name()));
            String name = previous.getString("export");
            if (name != null) exporting = new File(RecordingArchive.directory(this), name);
        }
        registerProjectionUpdates();
        show(page);
    }

    @SuppressLint("UnspecifiedRegisterReceiverFlag")
    private void registerProjectionUpdates() {
        IntentFilter events = new IntentFilter(ProjectionService.STATE_CHANGED);
        if (Build.VERSION.SDK_INT >= 33) {
            registerReceiver(projectionUpdate, events, Context.RECEIVER_NOT_EXPORTED);
        } else {
            // A signature permission restricts senders on Android versions without export flags.
            registerReceiver(projectionUpdate, events, getPackageName() + ".PROJECTION_INTERNAL", null);
        }
    }

    @Override protected void onResume() {
        super.onResume();
        updatePageStatus();
        if (refreshAfterWifi && page == Page.RECORDINGS) {
            refreshAfterWifi = false;
            refreshBoardRecordings();
        }
    }

    @Override protected void onPause() {
        if (playerReady && recordingPlayer.isPlaying()) {
            recordingPlayer.pause();
            setPlaybackIcon(false);
        }
        super.onPause();
    }

    @Override protected void onSaveInstanceState(Bundle out) {
        out.putString("page", page.name());
        if (exporting != null) out.putString("export", exporting.getName());
        super.onSaveInstanceState(out);
    }

    @Override protected void onDestroy() {
        unregisterReceiver(projectionUpdate);
        clearRecordingPreview();
        io.shutdownNow();
        super.onDestroy();
    }

    private void show(Page next) {
        if (page == Page.RECORDINGS) clearRecordingPreview();
        page = next;
        primary = null;
        status = null;
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(BACKGROUND);
        content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(dp(24), dp(20), dp(24), dp(24));
        scroll.addView(content);
        SystemBars.setContent(this, scroll);

        if (page == Page.HOME) {
            homeHeading();
            moduleCard(R.drawable.module_mirror, "投屏", "将手机画面分享至开发板", () -> show(Page.SCREEN));
            moduleCard(R.drawable.module_recorder, "录音", "从开发板导入录音", () -> {
                show(Page.RECORDINGS);
                refreshBoardRecordings();
            });
            moduleCard(R.drawable.module_camera, "相机", "浏览并下载开发板照片", () ->
                    startActivityForResult(new Intent(this, CameraAlbumActivity.class), OPEN_CAMERA_ALBUM));
            moduleCard(R.drawable.module_radio, "收音机", "添加、编辑和删除开发板电台", () ->
                    startActivity(new Intent(this, RadioStationsActivity.class)));
            return;
        }
        action(getString(R.string.navigation_back), this::backToParent, false);
        if (page == Page.SCREEN) renderScreen();
        if (page == Page.RECORDINGS) renderRecordings();
        if (page == Page.CAMERA) renderCamera();
        if (page == Page.ABOUT) renderAbout();
        if (page == Page.PRIVACY) renderPrivacy();
        updatePageStatus();
    }

    @Override public void onBackPressed() {
        if (page == Page.HOME) super.onBackPressed();
        else backToParent();
    }

    private void backToParent() {
        show(page == Page.PRIVACY ? Page.ABOUT : Page.HOME);
    }

    private void homeHeading() {
        LinearLayout header = new LinearLayout(this);
        header.setGravity(android.view.Gravity.CENTER_VERTICAL);
        TextView title = new TextView(this);
        title.setText(R.string.app_name);
        title.setTextSize(34);
        title.setTextColor(FOREGROUND);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        title.setAccessibilityHeading(true);
        header.addView(title, new LinearLayout.LayoutParams(0, -2, 1f));

        Button about = makeAction(getString(R.string.about_title), () -> show(Page.ABOUT), false);
        LinearLayout.LayoutParams buttonParams = new LinearLayout.LayoutParams(-2, -2);
        buttonParams.setMarginStart(dp(12));
        header.addView(about, buttonParams);
        add(header, 16);
    }

    private void renderAbout() {
        heading(getString(R.string.app_name));
        label(getString(R.string.app_name_alternate), 20, SECONDARY, 18);
        label(getString(R.string.about_body), 16, FOREGROUND, 18);
        try {
            var info = getPackageManager().getPackageInfo(getPackageName(), 0);
            label(getString(R.string.about_version, info.versionName, info.getLongVersionCode()),
                    15, SECONDARY, 16);
        } catch (PackageManager.NameNotFoundException ignored) {
        }
        action(getString(R.string.privacy_title), () -> show(Page.PRIVACY), false);
    }

    private void renderPrivacy() {
        heading(getString(R.string.privacy_title));
        action(getString(R.string.privacy_website), this::openPrivacyPolicy, false);
        policySection(R.string.privacy_connection_title, R.string.privacy_connection_body);
        policySection(R.string.privacy_media_title, R.string.privacy_media_body);
        policySection(R.string.privacy_radio_title, R.string.privacy_radio_body);
        policySection(R.string.privacy_control_title, R.string.privacy_control_body);
    }

    private void openPrivacyPolicy() {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, PRIVACY_POLICY_URL));
        } catch (ActivityNotFoundException error) {
            new AlertDialog.Builder(this)
                    .setMessage(getString(R.string.privacy_browser_unavailable, PRIVACY_POLICY_URL))
                    .setPositiveButton(android.R.string.ok, null)
                    .show();
        }
    }

    private void policySection(int title, int body) {
        TextView section = label(getString(title), 18, FOREGROUND, 8);
        section.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        section.setAccessibilityHeading(true);
        label(getString(body), 16, SECONDARY, 20);
    }

    private void renderScreen() {
        heading("投屏");
        label("将手机画面分享至开发板", 15, SECONDARY, 18);
        primary = action("开始投屏", this::toggleProjection, true);
        status = label("", 14, SECONDARY, 12);
        label("连接 Mosaico-Screen 后，开始投屏会自动打开开发板映屏。", 15, SECONDARY, 10);
        action("打开 Wi-Fi 设置", this::openWifi, false);
    }

    private void renderRecordings() {
        heading("开发板录音");
        primary = action("让开发板录音", this::toggleBoardRecording, true);
        status = label("", 14, SECONDARY, 10);
        LinearLayout toolbar = new LinearLayout(this);
        refreshRecordings = recordingToolbarButton(toolbar, "刷新", this::refreshBoardRecordings);
        selectRecordings = recordingToolbarButton(toolbar, "多选", () -> {
            selectingRecordings = !selectingRecordings;
            selectedRecordings.clear();
            renderBoardRecordingRows();
        });
        recordingToolbarButton(toolbar, "Wi-Fi 设置", this::openWifi);
        add(toolbar, 10);
        recordingPreview = new LinearLayout(this);
        recordingPreview.setOrientation(LinearLayout.VERTICAL);
        add(recordingPreview, 0);
        recordingRows = new LinearLayout(this);
        recordingRows.setOrientation(LinearLayout.VERTICAL);
        add(recordingRows, 0);
        downloadRecordings = action("下载录音", () -> saveBoardRecordings(new ArrayList<>(selectedRecordings)), true);
        renderBoardRecordingRows();
        label("本机录音", 15, SECONDARY, 18);
        File[] files = RecordingArchive.directory(this).listFiles(
                (dir, name) -> name.endsWith(".wav"));
        if (files == null || files.length == 0) {
            label("暂无录音", 15, SECONDARY, 14);
            return;
        }
        Arrays.sort(files, Comparator.comparingLong(File::lastModified).reversed());
        for (File file : files) {
            card(file.getName(), String.format(java.util.Locale.ROOT, "%.1f MB", file.length() / 1_000_000.0),
                    () -> offerExport(file));
        }
    }

    private void renderCamera() {
        heading("二维码分享");
        label("在开发板的「光影相机」选择「传到手机」。手机连接同一个 Wi-Fi，或加入板端分享页显示的热点。",
                16, SECONDARY, 18);
        action("打开系统相机扫码", () -> {
            try {
                startActivity(new Intent(MediaStore.INTENT_ACTION_STILL_IMAGE_CAMERA));
            } catch (ActivityNotFoundException error) {
                notice("请使用手机自带的扫码工具扫描开发板二维码。");
            }
        }, true);
        action("打开已复制的照片分享链接", this::promptForPhotoLink, false);
        label("系统相机可扫码打开照片页。如果相机没有扫码功能，请用手机自带的扫码工具。照片页面可以查看和下载原图。",
                14, SECONDARY, 16);
    }

    private void promptForPhotoLink() {
        EditText field = new EditText(this);
        field.setSingleLine(true);
        field.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
        field.setHint("http://");
        LinearLayout form = new LinearLayout(this);
        form.setPadding(dp(24), 0, dp(24), 0);
        form.addView(field, new LinearLayout.LayoutParams(-1, -2));
        AlertDialog dialog = new AlertDialog.Builder(this)
                .setTitle("照片分享链接")
                .setMessage("请粘贴从板端二维码打开的照片页面地址。")
                .setView(form)
                .setNegativeButton("取消", null)
                .setPositiveButton("打开", (window, item) -> {
                    String address = PhotoShareAddress.parse(field.getText().toString());
                    if (address == null) {
                        notice("请使用开发板上「传到手机」生成的照片分享链接。");
                        return;
                    }
                    try {
                        startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(address)));
                    } catch (ActivityNotFoundException error) {
                        notice("请在系统浏览器中打开照片分享链接。");
                    }
                }).create();
        field.requestFocus();
        dialog.show();
    }

    private void updatePageStatus() {
        if (primary == null) return;
        ProjectionService.State projection = ProjectionService.state();
        if (page == Page.SCREEN) {
            primary.setText(projection.phase() == ProjectionService.Phase.IDLE ? "开始投屏" : "停止投屏");
            status.setText(projection.message());
        } else if (page == Page.RECORDINGS) {
            boolean sharing = projection.phase() != ProjectionService.Phase.IDLE;
            boolean available = !sharing && !importing;
            primary.setText(boardRecording ? "停止开发板录音" : "让开发板录音");
            primary.setEnabled(available);
            refreshRecordings.setEnabled(available);
            selectRecordings.setEnabled(available && boardRecordings.length > 0);
            selectRecordings.setText(selectingRecordings ? "取消多选" : "多选");
            downloadRecordings.setVisibility(selectingRecordings ? View.VISIBLE : View.GONE);
            downloadRecordings.setEnabled(available && !selectedRecordings.isEmpty());
            downloadRecordings.setText("下载录音（" + selectedRecordings.size() + "）");
            for (int i = 0; i < recordingRows.getChildCount(); i++) {
                recordingRows.getChildAt(i).setEnabled(available);
            }
            status.setText(sharing ? "请先停止投屏，再使用录音。" : recordingStatus);
            status.setVisibility(sharing || !recordingStatus.isEmpty() ? View.VISIBLE : View.GONE);
        }
    }

    private void toggleProjection() {
        if (ProjectionService.state().phase() != ProjectionService.Phase.IDLE) {
            startService(new Intent(this, ProjectionService.class).setAction(ProjectionService.STOP));
            return;
        }
        if (importing) {
            notice("正在导入录音，导入完成后可以开始投屏。");
            return;
        }
        try {
            new BoardClient(this);
        } catch (IOException error) {
            status.setText(error.getMessage());
            return;
        }
        MediaProjectionManager manager = getSystemService(MediaProjectionManager.class);
        startActivityForResult(manager.createScreenCaptureIntent(), SHARE_SCREEN);
    }

    private Button recordingToolbarButton(LinearLayout row, String title, Runnable click) {
        Button button = makeAction(title, click, false);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, -2, 1f);
        if (row.getChildCount() != 0) params.setMarginStart(dp(8));
        row.addView(button, params);
        return button;
    }

    private ImageButton recordingIconButton(LinearLayout row, int icon, String label, Runnable click) {
        ImageButton button = new ImageButton(this);
        button.setImageResource(icon);
        button.setScaleType(android.widget.ImageView.ScaleType.CENTER);
        button.setContentDescription(label);
        button.setTooltipText(label);
        button.setBackground(new android.graphics.drawable.RippleDrawable(
                android.content.res.ColorStateList.valueOf(0x24ffffff), rounded(SURFACE), null));
        button.setOnClickListener(view -> click.run());
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(dp(52), dp(52));
        if (row.getChildCount() != 0) params.setMarginStart(dp(8));
        row.addView(button, params);
        return button;
    }

    private void setPlaybackIcon(boolean playing) {
        String label = playing ? "暂停" : "播放";
        playback.setImageResource(playing ? R.drawable.ic_recording_pause : R.drawable.ic_recording_play);
        playback.setContentDescription(label);
        playback.setTooltipText(label);
    }

    private void renderBoardRecordingRows() {
        recordingRows.removeAllViews();
        for (String name : boardRecordings) {
            Button button = makeAction(name, () -> {
                if (selectingRecordings) {
                    if (!selectedRecordings.add(name)) selectedRecordings.remove(name);
                    renderBoardRecordingRows();
                } else {
                    previewBoardRecording(name);
                }
            }, false);
            if (selectingRecordings) {
                boolean selected = selectedRecordings.contains(name);
                button.setText((selected ? "✓  " : "○  ") + name);
                button.setSelected(selected);
            }
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
            params.bottomMargin = dp(8);
            recordingRows.addView(button, params);
        }
        updatePageStatus();
    }

    @FunctionalInterface
    private interface RecordingOperation {
        Runnable run() throws IOException;
    }

    private void runRecording(String message, RecordingOperation operation) {
        if (importing || ProjectionService.state().phase() != ProjectionService.Phase.IDLE) return;
        importing = true;
        recordingStatus = message;
        updatePageStatus();
        io.execute(() -> {
            Runnable completion;
            try {
                completion = operation.run();
            } catch (IOException | SecurityException error) {
                completion = () -> recordingStatus = error.getMessage() == null
                        ? BoardClient.CONNECT_HINT : error.getMessage();
            }
            Runnable result = completion;
            runOnUiThread(() -> {
                importing = false;
                result.run();
                if (!isDestroyed()) updatePageStatus();
            });
        });
    }

    private void refreshBoardRecordings() {
        runRecording("正在读取开发板录音…", () -> {
            String[] names = RecordingArchive.boardRecordings(this);
            return () -> {
                boardRecordings = names;
                selectedRecordings.retainAll(Arrays.asList(names));
                recordingStatus = names.length == 0 ? "开发板上暂无录音。" : "点录音试听，或多选下载。";
                if (!isDestroyed() && page == Page.RECORDINGS) renderBoardRecordingRows();
            };
        });
    }

    private void toggleBoardRecording() {
        boolean stopping = boardRecording;
        runRecording(stopping ? "正在停止录音…" : "正在启动开发板录音…", () -> {
            new BoardClient(this).perform(stopping ? "record-stop" : "record");
            return () -> {
                boardRecording = !stopping;
                recordingStatus = stopping ? "录音已停止。" : "开发板正在录音。";
                if (stopping && !isDestroyed() && page == Page.RECORDINGS) refreshBoardRecordings();
            };
        });
    }

    private void previewBoardRecording(String name) {
        runRecording("正在读取录音…", () -> {
            File source = RecordingArchive.download(this, name, true);
            try {
                return prepareRecordingPreview(source, name, true);
            } finally {
                source.delete();
            }
        });
    }

    private Runnable prepareRecordingPreview(File source, String name, boolean canDownload) throws IOException {
        File playable = RecordingArchive.playable(this, source);
        return () -> {
            if (isDestroyed() || page != Page.RECORDINGS) {
                playable.delete();
                return;
            }
            recordingStatus = "";
            showRecordingPlayer(playable, name, canDownload);
        };
    }

    private void saveBoardRecordings(List<String> names) {
        runRecording("正在下载录音…", () -> {
            int saved = 0;
            try {
                for (String name : names) {
                    RecordingArchive.download(this, name, false);
                    ++saved;
                }
            } catch (IOException error) {
                throw new IOException("已保存 " + saved + " 条。" + error.getMessage(), error);
            }
            return () -> {
                selectedRecordings.removeAll(names);
                recordingStatus = "已保存 " + names.size() + " 条到本机录音。";
                if (!isDestroyed() && page == Page.RECORDINGS) show(Page.RECORDINGS);
            };
        });
    }

    private void showRecordingPlayer(File file, String name, boolean canDownload) {
        clearRecordingPreview();
        temporaryPreview = file;
        TextView title = new TextView(this);
        title.setText(name);
        title.setTextColor(FOREGROUND);
        recordingPreview.addView(title);
        LinearLayout controls = new LinearLayout(this);
        playback = recordingIconButton(controls, R.drawable.ic_recording_play, "正在准备试听", () -> {
            if (recordingPlayer.isPlaying()) {
                recordingPlayer.pause();
                setPlaybackIcon(false);
            } else {
                recordingPlayer.start();
                setPlaybackIcon(true);
            }
        });
        playback.setEnabled(false);
        if (canDownload) recordingIconButton(controls, R.drawable.ic_recording_download, "下载",
                () -> saveBoardRecordings(Collections.singletonList(name)));
        recordingIconButton(controls, R.drawable.ic_recording_close, "关闭", this::clearRecordingPreview);
        recordingPreview.addView(controls);
        MediaPlayer player = new MediaPlayer();
        recordingPlayer = player;
        try (var input = new FileInputStream(file)) {
            player.setDataSource(input.getFD());
            player.setOnPreparedListener(current -> {
                if (current != recordingPlayer) return;
                playerReady = true;
                setPlaybackIcon(false);
                playback.setEnabled(true);
            });
            player.setOnCompletionListener(current -> {
                if (current == recordingPlayer) setPlaybackIcon(false);
            });
            player.setOnErrorListener((current, what, extra) -> {
                if (current == recordingPlayer) {
                    clearRecordingPreview();
                    recordingStatus = "无法播放这条录音。";
                    updatePageStatus();
                }
                return true;
            });
            player.prepareAsync();
        } catch (IOException | RuntimeException error) {
            clearRecordingPreview();
            recordingStatus = "无法播放这条录音。";
            updatePageStatus();
        }
    }

    private void clearRecordingPreview() {
        playerReady = false;
        if (recordingPlayer != null) {
            recordingPlayer.release();
            recordingPlayer = null;
        }
        if (temporaryPreview != null) {
            temporaryPreview.delete();
            temporaryPreview = null;
        }
        if (recordingPreview != null) recordingPreview.removeAllViews();
    }

    private void offerExport(File file) {
        new AlertDialog.Builder(this).setTitle(file.getName())
                .setItems(new String[]{"试听", "存储到文件"}, (dialog, item) -> {
                    if (item == 0) {
                        runRecording("正在准备试听…", () -> prepareRecordingPreview(file, file.getName(), false));
                        return;
                    }
                    exporting = file;
                    Intent request = new Intent(Intent.ACTION_CREATE_DOCUMENT);
                    request.addCategory(Intent.CATEGORY_OPENABLE);
                    request.setType("audio/wav");
                    request.putExtra(Intent.EXTRA_TITLE, file.getName());
                    startActivityForResult(request, EXPORT_WAV);
                }).setNegativeButton("取消", null).show();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == OPEN_CAMERA_ALBUM && result == CameraAlbumActivity.OPEN_QR) {
            show(Page.CAMERA);
            return;
        }
        if (request == SHARE_SCREEN) {
            if (result != RESULT_OK || data == null) return;
            Rect bounds;
            if (Build.VERSION.SDK_INT >= 30) {
                bounds = getWindowManager().getMaximumWindowMetrics().getBounds();
            } else {
                var metrics = new android.util.DisplayMetrics();
                getWindowManager().getDefaultDisplay().getRealMetrics(metrics);
                bounds = new Rect(0, 0, metrics.widthPixels, metrics.heightPixels);
            }
            Intent service = new Intent(this, ProjectionService.class)
                    .putExtra(ProjectionService.RESULT, result)
                    .putExtra(ProjectionService.CONSENT, data)
                    .putExtra(ProjectionService.WIDTH, bounds.width())
                    .putExtra(ProjectionService.HEIGHT, bounds.height())
                    .putExtra(ProjectionService.DENSITY, getResources().getDisplayMetrics().densityDpi);
            startForegroundService(service);
        } else if (request == EXPORT_WAV) {
            File file = exporting;
            exporting = null;
            if (result == RESULT_OK && data != null && data.getData() != null && file != null) {
                export(file, data.getData());
            }
        }
    }

    private void export(File file, Uri destination) {
        io.execute(() -> {
            String message;
            try (OutputStream output = getContentResolver().openOutputStream(destination)) {
                if (output == null) throw new IOException("不能打开目标文件。");
                Files.copy(file.toPath(), output);
                message = "录音已存储到文件。";
            } catch (IOException | SecurityException error) {
                message = "无法导出录音，请重试。";
            }
            String result = message;
            runOnUiThread(() -> {
                if (!isDestroyed()) notice(result);
            });
        });
    }

    private void openWifi() {
        refreshAfterWifi = page == Page.RECORDINGS;
        startActivity(new Intent(Settings.ACTION_WIFI_SETTINGS));
    }

    private void notice(String text) {
        new AlertDialog.Builder(this).setMessage(text).setPositiveButton("好", null).show();
    }

    private void heading(String title) {
        TextView view = label(title, 34, FOREGROUND, 12);
        view.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        view.setAccessibilityHeading(true);
    }

    private void card(String title, String subtitle, Runnable click) {
        Button button = action(title + "\n" + subtitle, click, false);
        button.setMinHeight(dp(72));
        button.setBackground(rounded(SURFACE));
    }

    private void moduleCard(int iconId, String title, String subtitle, Runnable click) {
        Button button = action("", click, false);
        String titleAndSubtitle = title + "\n" + subtitle;
        android.text.SpannableString text = new android.text.SpannableString(titleAndSubtitle);
        int subtitleStart = title.length() + 1;
        text.setSpan(new android.text.style.StyleSpan(Typeface.BOLD), 0, title.length(), 0);
        text.setSpan(new android.text.style.ForegroundColorSpan(SECONDARY), subtitleStart, text.length(), 0);
        text.setSpan(new android.text.style.RelativeSizeSpan(0.85f), subtitleStart, text.length(), 0);
        button.setMinHeight(dp(88));
        var icon = getDrawable(iconId);
        icon.setBounds(0, 0, dp(48), dp(48));
        button.setCompoundDrawablesRelative(icon, null, null, null);
        button.setCompoundDrawablePadding(dp(14));
        button.setText(text);
    }

    private Button action(String title, Runnable click, boolean accent) {
        Button button = makeAction(title, click, accent);
        add(button, 10);
        return button;
    }

    private Button makeAction(String title, Runnable click, boolean accent) {
        Button button = new Button(this);
        button.setAllCaps(false);
        button.setText(title);
        button.setTextColor(accent ? BACKGROUND : FOREGROUND);
        button.setTextSize(17);
        button.setMinHeight(dp(52));
        button.setGravity(android.view.Gravity.START | android.view.Gravity.CENTER_VERTICAL);
        button.setPadding(dp(16), dp(12), dp(16), dp(12));
        button.setBackground(rounded(accent ? ACCENT : SURFACE));
        button.setOnClickListener(view -> click.run());
        return button;
    }

    private TextView label(String value, int size, int color, int margin) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        add(view, margin);
        return view;
    }

    private void add(View view, int margin) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.bottomMargin = dp(margin);
        content.addView(view, params);
    }

    private GradientDrawable rounded(int color) {
        GradientDrawable background = new GradientDrawable();
        background.setColor(color);
        background.setCornerRadius(dp(16));
        return background;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
