package dev.mosaico.companion;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.RectF;
import android.hardware.display.DisplayManager;
import android.hardware.display.VirtualDisplay;
import android.media.Image;
import android.media.ImageReader;
import android.media.projection.MediaProjection;
import android.media.projection.MediaProjectionManager;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.Looper;
import android.os.SystemClock;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;

public final class ProjectionService extends Service {
    static final String STATE_CHANGED = "dev.mosaico.companion.PROJECTION_STATE";
    static final String STOP = "dev.mosaico.companion.STOP_PROJECTION";
    static final String CONSENT = "consent";
    static final String RESULT = "result";
    static final String WIDTH = "width";
    static final String HEIGHT = "height";
    static final String DENSITY = "density";

    private static final int NOTICE_ID = 1;
    private static final String CHANNEL = "projection";
    private static final int MAX_CAPTURE_EDGE = 960;
    private static final long FRAME_INTERVAL = 1000 / 30;
    private static final int FAILURE_LIMIT = 5;

    enum Phase { IDLE, STARTING, ACTIVE }
    record State(Phase phase, String message) {}
    private static volatile State state = new State(Phase.IDLE, "等待开始投屏");

    private final Handler main = new Handler(Looper.getMainLooper());
    private volatile boolean closing;
    private HandlerThread frameThread;
    private Handler frames;

    // Capture, conversion and HTTP POST are serialized on the frame thread.
    private MediaProjection projection;
    private VirtualDisplay display;
    private ImageReader reader;
    private BoardClient board;
    private int density;
    private int edge;
    private String scale;
    private int failures;
    private boolean frameDelivered;
    private long nextFrame;
    private Bitmap source;
    private Bitmap square;
    private Canvas squareCanvas;
    private ByteBuffer trailingPadding;
    private final Paint paint = new Paint(Paint.FILTER_BITMAP_FLAG);
    private final ByteArrayOutputStream jpeg = new ByteArrayOutputStream(96 * 1024);

    static State state() {
        return state;
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int ignored, int startId) {
        if (intent == null || STOP.equals(intent.getAction())) {
            stopProjection("投屏已停止");
            return START_NOT_STICKY;
        }
        if (frameThread != null) return START_NOT_STICKY;

        final Intent consent = Build.VERSION.SDK_INT >= 33
                ? intent.getParcelableExtra(CONSENT, Intent.class) : intent.getParcelableExtra(CONSENT);
        if (consent == null) {
            stopProjection("系统未授权屏幕共享。");
            return START_NOT_STICKY;
        }
        getSystemService(NotificationManager.class).createNotificationChannel(
                new NotificationChannel(CHANNEL, "投屏", NotificationManager.IMPORTANCE_LOW));
        startForeground(NOTICE_ID, notice(), ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);
        publish(Phase.STARTING, "正在连接开发板…");
        frameThread = new HandlerThread("mosaico-frames");
        frameThread.start();
        frames = new Handler(frameThread.getLooper());
        int width = intent.getIntExtra(WIDTH, 720);
        int height = intent.getIntExtra(HEIGHT, 1280);
        density = intent.getIntExtra(DENSITY, getResources().getDisplayMetrics().densityDpi);
        int result = intent.getIntExtra(RESULT, 0);
        frames.post(() -> initialize(consent, result, width, height));
        return START_NOT_STICKY;
    }

    private Notification notice() {
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class),
                PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        Intent stop = new Intent(this, ProjectionService.class).setAction(STOP);
        PendingIntent end = PendingIntent.getService(this, 0, stop,
                PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        return new Notification.Builder(this, CHANNEL)
                .setContentTitle(getString(R.string.projection_notification_title, getString(R.string.app_name)))
                .setContentText("点按可返回投屏控制。")
                .setSmallIcon(R.drawable.ic_mosaico)
                .setContentIntent(open)
                .addAction(new Notification.Action.Builder(null, "停止投屏", end).build())
                .setOngoing(true)
                .build();
    }

    private void initialize(Intent consent, int result, int width, int height) {
        if (closing) return;
        try {
            board = new BoardClient(this);
            BoardClient.Screen info = prepareReceiver();
            edge = info.edge();
            scale = info.scale();
            if (closing) return;
            projection = getSystemService(MediaProjectionManager.class).getMediaProjection(result, consent);
            if (projection == null) throw new IOException("系统未授权屏幕共享。");
            projection.registerCallback(callback, frames);
            square = Bitmap.createBitmap(edge, edge, Bitmap.Config.ARGB_8888);
            squareCanvas = new Canvas(square);
            setCaptureSize(width, height);
        } catch (IOException | RuntimeException error) {
            fail(error instanceof IOException ? message(error) : "无法开始屏幕共享，请重新授权。");
        }
    }

    private BoardClient.Screen prepareReceiver() throws IOException {
        try {
            return board.screenInfo();
        } catch (IOException ignored) {
            // A board with its hotspot running may still be on the desktop.
        }
        if (closing) throw new IOException("投屏已停止");
        IOException startError = null;
        try {
            board.perform("mirror");
        } catch (IOException error) {
            startError = error;
        }
        for (int attempt = 0; attempt < 3 && !closing; ++attempt) {
            if (attempt > 0) SystemClock.sleep(300);
            try {
                return board.screenInfo();
            } catch (IOException error) {
                if (startError == null && attempt == 2) {
                    throw new IOException("开发板的映屏服务未就绪，请打开开发板上的「映屏」后重试。", error);
                }
            }
        }
        if (startError != null) throw startError;
        throw new IOException("投屏已停止");
    }

    private final MediaProjection.Callback callback = new MediaProjection.Callback() {
        @Override
        public void onStop() {
            fail("系统已停止屏幕共享。");
        }

        @Override
        public void onCapturedContentResize(int width, int height) {
            if (closing || width <= 0 || height <= 0) return;
            try {
                setCaptureSize(width, height);
            } catch (RuntimeException error) {
                fail("共享画面调整失败，请重新开始投屏。");
            }
        }
    };

    @Override
    public void onConfigurationChanged(Configuration configuration) {
        super.onConfigurationChanged(configuration);
        if (Build.VERSION.SDK_INT >= 34 || frames == null) return;
        boolean landscape = configuration.orientation == Configuration.ORIENTATION_LANDSCAPE;
        frames.post(() -> {
            if (!closing && reader != null && (reader.getWidth() > reader.getHeight()) != landscape) {
                try {
                    setCaptureSize(reader.getHeight(), reader.getWidth());
                } catch (RuntimeException error) {
                    fail("共享画面调整失败，请重新开始投屏。");
                }
            }
        });
    }

    private void setCaptureSize(int width, int height) {
        float factor = Math.min(1f, (float) MAX_CAPTURE_EDGE / Math.max(width, height));
        width = Math.max(1, Math.round(width * factor));
        height = Math.max(1, Math.round(height * factor));
        if (reader != null && reader.getWidth() == width && reader.getHeight() == height) return;
        ImageReader retired = reader;
        reader = ImageReader.newInstance(width, height, PixelFormat.RGBA_8888, 2);
        try {
            reader.setOnImageAvailableListener(this::render, frames);
            if (display == null) {
                display = projection.createVirtualDisplay(getString(R.string.app_name), width, height, density,
                        DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, reader.getSurface(), null, frames);
                if (display == null) throw new IllegalStateException("Display unavailable");
            } else {
                display.setSurface(null);
                display.resize(width, height, density);
                display.setSurface(reader.getSurface());
            }
        } finally {
            if (retired != null) retired.close();
        }
    }

    private void render(ImageReader current) {
        if (closing || current != reader) return;
        try {
            final byte[] payload;
            try (Image image = current.acquireLatestImage()) {
                long now = SystemClock.uptimeMillis();
                if (image == null || now < nextFrame) return;
                nextFrame = now + FRAME_INTERVAL;
                payload = encode(image);
            }
            if (closing) return;
            scale = board.sendFrame(payload, scale);
            failures = 0;
            if (!frameDelivered) {
                frameDelivered = true;
                main.post(() -> {
                    if (!closing) publish(Phase.ACTIVE, "正在投屏");
                });
            }
        } catch (IOException | RuntimeException error) {
            nextFrame = SystemClock.uptimeMillis() + 250;
            if (++failures >= FAILURE_LIMIT) fail("画面传输失败，请确认开发板仍在「映屏」页面。");
        }
    }

    private byte[] encode(Image image) {
        Image.Plane plane = image.getPlanes()[0];
        int width = image.getWidth();
        int height = image.getHeight();
        int stride = plane.getRowStride();
        if (plane.getPixelStride() != 4 || stride < width * 4 || stride % 4 != 0) {
            throw new IllegalStateException("Unsupported capture format");
        }
        int paddedWidth = stride / 4;
        if (source == null || source.getWidth() != paddedWidth || source.getHeight() != height) {
            if (source != null) source.recycle();
            source = Bitmap.createBitmap(paddedWidth, height, Bitmap.Config.ARGB_8888);
        }
        ByteBuffer data = plane.getBuffer();
        int bitmapBytes = source.getByteCount();
        if (data.remaining() < bitmapBytes) {
            if (data.remaining() < stride * (height - 1) + width * 4) {
                throw new IllegalStateException("Incomplete capture frame");
            }
            if (trailingPadding == null || trailingPadding.capacity() < bitmapBytes) {
                trailingPadding = ByteBuffer.allocateDirect(bitmapBytes);
            }
            trailingPadding.clear();
            trailingPadding.limit(bitmapBytes);
            trailingPadding.put(data);
            trailingPadding.position(0);
            data = trailingPadding;
        }
        source.copyPixelsFromBuffer(data);
        squareCanvas.drawColor(Color.BLACK);
        float fit = Math.min((float) edge / width, (float) edge / height);
        float factor = switch (scale) {
            case "fill" -> Math.max((float) edge / width, (float) edge / height);
            case "zoom" -> fit * 1.5f;
            default -> fit;
        };
        float scaledWidth = factor * width;
        float scaledHeight = factor * height;
        float left = (edge - scaledWidth) * 0.5f;
        float top = (edge - scaledHeight) * ("zoom".equals(scale) && scaledHeight > edge ? 0.15f : 0.5f);
        squareCanvas.drawBitmap(source, new Rect(0, 0, width, height),
                new RectF(left, top, left + scaledWidth, top + scaledHeight), paint);
        jpeg.reset();
        if (!square.compress(Bitmap.CompressFormat.JPEG, 50, jpeg)) {
            throw new IllegalStateException("Cannot encode frame");
        }
        return jpeg.toByteArray();
    }

    private static String message(Exception error) {
        return error.getMessage() == null ? BoardClient.CONNECT_HINT : error.getMessage();
    }

    private void fail(String message) {
        main.post(() -> stopProjection(message));
    }

    private void publish(Phase phase, String message) {
        state = new State(phase, message);
        sendBroadcast(new Intent(STATE_CHANGED).setPackage(getPackageName()));
    }

    private void stopProjection(String message) {
        if (closing) return;
        closing = true;
        publish(Phase.IDLE, message);
        stopSelf();
    }

    @Override
    public void onDestroy() {
        if (!closing) {
            closing = true;
            publish(Phase.IDLE, "投屏已停止");
        }
        if (frames != null) {
            frames.post(() -> {
                if (display != null) display.release();
                if (reader != null) reader.close();
                if (projection != null) {
                    projection.unregisterCallback(callback);
                    projection.stop();
                }
                if (source != null) source.recycle();
                if (square != null) square.recycle();
                if (projection != null && board != null) {
                    try { board.perform("mirror-stop"); }
                    catch (IOException ignored) { }
                }
                frameThread.quitSafely();
            });
        }
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }
}
