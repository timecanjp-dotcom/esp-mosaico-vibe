package dev.mosaico.companion;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ContentValues;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.provider.MediaStore;
import android.provider.Settings;
import android.util.LruCache;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AbsListView;
import android.widget.BaseAdapter;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.GridView;
import android.widget.LinearLayout;
import android.widget.ImageView;
import android.widget.TextView;

import java.io.IOException;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

public final class CameraAlbumActivity extends Activity {
    static final int OPEN_QR = RESULT_FIRST_USER;
    private static final int BACKGROUND = 0xff090a0b;
    private static final int SURFACE = 0xff191b1d;
    private static final int FOREGROUND = 0xfff3f4f2;
    private static final int SECONDARY = 0xffb2b7ba;
    private static final int ACCENT = 0xffff6439;
    private final ExecutorService transfers = Executors.newSingleThreadExecutor();
    private final ExecutorService previews = Executors.newSingleThreadExecutor();
    private final LruCache<Long, Bitmap> cache = new LruCache<>(96);
    private final List<Long> ids = new ArrayList<>();
    private final Set<Long> selection = new HashSet<>();
    private CameraAlbumClient client;
    private long next;
    private boolean loading, saving, pageFailed, selecting;
    private TextView message;
    private Button save, retry, select;
    private GridView grid;
    private final AlbumAdapter adapter = new AlbumAdapter();

    @Override protected void onCreate(Bundle previous) {
        super.onCreate(previous);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setBackgroundColor(BACKGROUND);
        page.setPadding(dp(16), dp(8), dp(16), dp(12));

        LinearLayout toolbar = new LinearLayout(this);
        toolbar.setGravity(Gravity.CENTER_VERTICAL);
        toolbar.addView(button("‹ 返回", this::finish, false));
        TextView title = text("开发板照片", 22, FOREGROUND);
        title.setGravity(Gravity.CENTER);
        title.setAccessibilityHeading(true);
        toolbar.addView(title, new LinearLayout.LayoutParams(0, -2, 1));
        toolbar.addView(button("二维码", () -> {
            setResult(OPEN_QR);
            finish();
        }, false));
        page.addView(toolbar);

        LinearLayout help = new LinearLayout(this);
        help.setGravity(Gravity.CENTER_VERTICAL);
        message = text("", 14, SECONDARY);
        help.addView(message, new LinearLayout.LayoutParams(0, -2, 1));
        retry = button("刷新", () -> load(!pageFailed), false);
        select = button("多选", () -> {
            selecting = !selecting;
            selection.clear();
            adapter.notifyDataSetChanged();
            updateControls();
        }, false);
        help.addView(retry);
        help.addView(select);
        page.addView(help);
        page.addView(button("让开发板拍照", this::capture, false));
        grid = new GridView(this);
        grid.setNumColumns(3);
        grid.setHorizontalSpacing(dp(8));
        grid.setVerticalSpacing(dp(8));
        grid.setStretchMode(GridView.STRETCH_COLUMN_WIDTH);
        grid.setAdapter(adapter);
        grid.setContentDescription("板端照片缩略图");
        grid.setOnItemClickListener((parent, view, position, rowId) -> {
            if (saving) return;
            long id = ids.get(position);
            if (!selecting) {
                showPhoto(id);
                return;
            }
            if (!selection.add(id)) selection.remove(id);
            ((PhotoTile) view).updateSelection(id);
            updateControls();
        });
        grid.setOnScrollListener(new AbsListView.OnScrollListener() {
            @Override public void onScrollStateChanged(AbsListView view, int state) {}
            @Override public void onScroll(AbsListView view, int first, int visible, int total) {
                if (visible > 0 && first + visible >= total - 3 && !pageFailed) load(false);
            }
        });
        page.addView(grid, new LinearLayout.LayoutParams(-1, 0, 1));
        save = button("", this::download, true);
        page.addView(save, new LinearLayout.LayoutParams(-1, -2));
        Button wifi = button("打开 Wi-Fi 设置", () -> {
            try { startActivity(new Intent(Settings.ACTION_WIFI_SETTINGS)); }
            catch (ActivityNotFoundException error) { message.setText(CameraAlbumClient.CONNECT); }
        }, false);
        page.addView(wifi, new LinearLayout.LayoutParams(-1, -2));
        SystemBars.setContent(this, page);
        load(true);
    }

    @Override protected void onResume() {
        super.onResume();
        if (client == null) load(true);
    }

    @Override protected void onDestroy() {
        previews.shutdownNow();
        transfers.shutdownNow();
        super.onDestroy();
    }

    private void capture() {
        if (loading || saving) return;
        loading = true;
        message.setText("正在请求开发板拍照…");
        updateControls();
        transfers.execute(() -> {
            String error = null;
            try {
                new BoardClient(this).perform("photo");
            } catch (IOException e) { error = e.getMessage(); }
            String failure = error;
            runOnUiThread(() -> {
                if (isDestroyed()) return;
                loading = false;
                if (failure == null) load(true);
                else { message.setText(failure); updateControls(); }
            });
        });
    }

    private void load(boolean reset) {
        if (loading || saving || (!reset && next == 0)) return;
        loading = true;
        pageFailed = false;
        if (reset) {
            client = null;
            next = 0;
            ids.clear();
            selection.clear();
            cache.evictAll();
            adapter.notifyDataSetChanged();
            grid.setSelection(0);
        }
        message.setText("正在读取开发板照片…");
        updateControls();
        CameraAlbumClient existing = client;
        long before = next;
        transfers.execute(() -> {
            try {
                CameraAlbumClient source = reset ? new CameraAlbumClient(this) : existing;
                CameraAlbumClient.Page result = source.page(before);
                runOnUiThread(() -> {
                    if (isDestroyed()) return;
                    client = source;
                    next = result.next();
                    ids.addAll(result.ids());
                    loading = false;
                    message.setText(ids.isEmpty() ? "开发板上暂无照片。" : "点照片看大图。");
                    adapter.notifyDataSetChanged();
                    updateControls();
                });
            } catch (IOException error) {
                runOnUiThread(() -> {
                    if (isDestroyed()) return;
                    loading = false;
                    pageFailed = !reset;
                    message.setText(reset ? CameraAlbumClient.CONNECT : "更多照片加载失败，请刷新重试。");
                    updateControls();
                });
            }
        });
    }

    private void download() {
        if (client == null || loading || saving || selection.isEmpty()) return;
        CameraAlbumClient source = client;
        List<Long> items = new ArrayList<>();
        for (long id : ids) if (selection.contains(id)) items.add(id);
        saving = true;
        updateControls();
        message.setText("正在保存 " + items.size() + " 张照片…");
        transfers.execute(() -> {
            List<Long> saved = new ArrayList<>();
            for (long id : items) {
                if (Thread.currentThread().isInterrupted()) break;
                try {
                    savePhoto(source.namedJpeg(id));
                    saved.add(id);
                } catch (IOException | SecurityException error) {
                    break;
                }
            }
            runOnUiThread(() -> {
                if (isDestroyed()) return;
                selection.removeAll(saved);
                saving = false;
                adapter.notifyDataSetChanged();
                message.setText(saved.size() == items.size() ? "已保存 " + saved.size() + " 张原图到相册。"
                        : "已保存 " + saved.size() + " 张。剩余照片仍选中，可以重试。");
                updateControls();
            });
        });
    }

    private void showPhoto(long id) {
        var source = client;
        if (source == null) return;
        var image = new ImageView(this);
        image.setScaleType(ImageView.ScaleType.FIT_CENTER);
        image.setContentDescription(CameraAlbumClient.filename(id));
        image.setMinimumHeight(dp(280));
        var dialog = new AlertDialog.Builder(this).setTitle("正在读取原图…")
                .setView(image).setNegativeButton("关闭", null).show();
        transfers.execute(() -> {
            Bitmap photo = null;
            try {
                byte[] data = source.jpeg(id);
                photo = BitmapFactory.decodeByteArray(data, 0, data.length);
            } catch (IOException ignored) {
                // The dialog reports the failed request.
            }
            Bitmap result = photo;
            runOnUiThread(() -> {
                if (isDestroyed() || !dialog.isShowing()) return;
                dialog.setTitle(result == null ? "原图加载失败" : CameraAlbumClient.filename(id));
                image.setImageBitmap(result);
            });
        });
    }

    private void savePhoto(CameraAlbumClient.Photo photo) throws IOException {
        ContentValues values = new ContentValues();
        values.put(MediaStore.Images.Media.DISPLAY_NAME, photo.filename());
        values.put(MediaStore.Images.Media.MIME_TYPE, "image/jpeg");
        values.put(MediaStore.Images.Media.RELATIVE_PATH, "Pictures/Mosaico");
        values.put(MediaStore.Images.Media.IS_PENDING, 1);
        var resolver = getContentResolver();
        Uri uri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values);
        if (uri == null) throw new IOException("无法创建照片文件。");
        boolean published = false;
        try {
            try (var output = resolver.openOutputStream(uri)) {
                if (output == null) throw new IOException("无法写入照片文件。");
                output.write(photo.data());
            }
            values.clear();
            values.put(MediaStore.Images.Media.IS_PENDING, 0);
            if (resolver.update(uri, values, null, null) != 1) throw new IOException("无法保存照片。");
            published = true;
        } finally {
            if (!published) resolver.delete(uri, null, null);
        }
    }

    private void updateControls() {
        retry.setEnabled(!loading && !saving);
        select.setEnabled(!saving);
        select.setText(selecting ? "取消多选" : "多选");
        save.setVisibility(selecting ? View.VISIBLE : View.GONE);
        save.setEnabled(!loading && !saving && !selection.isEmpty());
        save.setAlpha(save.isEnabled() ? 1f : 0.5f);
        save.setText(selection.isEmpty() ? "下载原图" : "下载原图（" + selection.size() + "）");
    }

    private final class AlbumAdapter extends BaseAdapter {
        @Override public int getCount() { return ids.size(); }
        @Override public Long getItem(int position) { return ids.get(position); }
        @Override public long getItemId(int position) { return getItem(position); }
        @Override public boolean hasStableIds() { return true; }
        @Override public View getView(int position, View recycled, ViewGroup parent) {
            PhotoTile tile = recycled instanceof PhotoTile existing ? existing : new PhotoTile();
            tile.bind(getItem(position));
            return tile;
        }
    }

    private final class PhotoTile extends FrameLayout {
        private final ImageView image;
        private final TextView check;
        private Future<?> work;
        private long id;
        private CameraAlbumClient boundSource;
        private boolean hasImage;

        PhotoTile() {
            super(CameraAlbumActivity.this);
            setBackground(rounded(SURFACE));
            setClipToOutline(true);
            image = new ImageView(CameraAlbumActivity.this);
            image.setScaleType(ImageView.ScaleType.CENTER_CROP);
            addView(image, new FrameLayout.LayoutParams(-1, -1));
            check = text("", 19, FOREGROUND);
            check.setGravity(Gravity.CENTER);
            check.setBackground(rounded(BACKGROUND));
            LayoutParams corner = new FrameLayout.LayoutParams(dp(26), dp(26), Gravity.TOP | Gravity.END);
            corner.setMargins(dp(5), dp(5), dp(5), dp(5));
            addView(check, corner);
        }

        @Override protected void onMeasure(int width, int height) {
            super.onMeasure(width, MeasureSpec.makeMeasureSpec(MeasureSpec.getSize(width), MeasureSpec.EXACTLY));
        }

        void bind(long photo) {
            if (id != photo || boundSource != client) {
                if (work != null) work.cancel(true);
                work = null;
                id = photo;
                boundSource = client;
                image.setImageDrawable(null);
                hasImage = false;
            }
            updateSelection(photo);
            loadPreview();
        }

        @Override protected void onAttachedToWindow() {
            super.onAttachedToWindow();
            loadPreview();
        }

        @Override protected void onDetachedFromWindow() {
            if (work != null) work.cancel(true);
            work = null;
            super.onDetachedFromWindow();
        }

        private void loadPreview() {
            CameraAlbumClient source = client;
            long photo = id;
            if (source == null || photo == 0 || hasImage || work != null) return;
            Bitmap cached = cache.get(photo);
            if (cached != null) {
                image.setImageBitmap(cached);
                hasImage = true;
                return;
            }
            work = previews.submit(() -> {
                Bitmap bitmap = null;
                try {
                    byte[] jpeg = source.jpeg(photo);
                    var options = new BitmapFactory.Options();
                    options.inSampleSize = 2;
                    bitmap = BitmapFactory.decodeByteArray(jpeg, 0, jpeg.length, options);
                } catch (IOException ignored) {
                    // A missing preview leaves the photo selectable.
                }
                if (Thread.currentThread().isInterrupted()) return;
                Bitmap result = bitmap;
                runOnUiThread(() -> {
                    if (source != client || isDestroyed() || id != photo) return;
                    work = null;
                    if (result == null) return;
                    cache.put(photo, result);
                    image.setImageBitmap(result);
                    hasImage = true;
                });
            });
        }

        void updateSelection(long photo) {
            boolean selected = selection.contains(photo);
            check.setVisibility(selecting ? View.VISIBLE : View.GONE);
            check.setText(selected ? "✓" : "○");
            check.setTextColor(selected ? ACCENT : FOREGROUND);
            setContentDescription(CameraAlbumClient.filename(photo) + (selected ? "，已选择" : selecting ? "" : "，查看大图"));
        }
    }

    private Button button(String label, Runnable action, boolean primary) {
        Button button = new Button(this);
        button.setAllCaps(false);
        button.setText(label);
        button.setTextColor(primary ? BACKGROUND : FOREGROUND);
        button.setMinHeight(dp(48));
        button.setBackground(rounded(primary ? ACCENT : SURFACE));
        button.setOnClickListener(view -> action.run());
        return button;
    }

    private TextView text(String label, int size, int color) {
        TextView view = new TextView(this);
        view.setText(label);
        view.setTextSize(size);
        view.setTextColor(color);
        return view;
    }

    private GradientDrawable rounded(int color) {
        GradientDrawable background = new GradientDrawable();
        background.setColor(color);
        background.setCornerRadius(dp(12));
        return background;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
