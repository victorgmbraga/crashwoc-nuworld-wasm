package com.crashwoc.nuworld;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.content.DialogInterface;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;

import java.util.Locale;

final class NuWorldLower implements DisplayManager.DisplayListener, SurfaceHolder.Callback,
        DialogInterface.OnCancelListener, Runnable {
    private static final int SHORT = 1080, LONG = 1240;

    private final Activity activity;
    private final Handler main = new Handler(Looper.getMainLooper());
    private Screen screen;
    private boolean started, any;

    NuWorldLower(Activity activity) {
        this.activity = activity;
    }

    private static native void surface(Surface surface, int width, int height);

    static boolean thor(String maker, String model) {
        String name = (maker + " " + model).toLowerCase(Locale.ROOT);
        return name.contains("ayn") || name.contains("thor");
    }

    static boolean fits(int width, int height) {
        return Math.min(width, height) == SHORT && Math.max(width, height) == LONG;
    }

    private boolean ours(Display display) {
        Display.Mode mode = display.getMode();
        boolean ours = any || (thor(Build.MANUFACTURER, Build.MODEL)
                && fits(mode.getPhysicalWidth(), mode.getPhysicalHeight()));
        Log.i("NuWorld", "second display on " + Build.MANUFACTURER + " " + Build.MODEL + ": " + display.getName() + ", "
                + mode.getPhysicalWidth() + " x " + mode.getPhysicalHeight() + (ours ? "" : ", not used"));
        return ours;
    }

    void start(boolean any) {
        this.any = any;
        started = true;
        displays().registerDisplayListener(this, main);
        run();
    }

    void stop() {
        started = false;
        displays().unregisterDisplayListener(this);
        main.removeCallbacks(this);
        close();
    }

    private DisplayManager displays() {
        return (DisplayManager) activity.getSystemService(Context.DISPLAY_SERVICE);
    }

    private void close() {
        Screen open = screen;
        screen = null;
        if (open != null) {
            open.dismiss();
        }
    }

    @Override
    public void run() {
        int own = activity.getWindowManager().getDefaultDisplay().getDisplayId();
        if (!started || (screen != null && screen.isShowing() && screen.getDisplay().getDisplayId() != own)) {
            return;
        }
        close();
        for (Display display : displays().getDisplays()) {
            if (display.getDisplayId() != own && ours(display)) {
                open(display);
                return;
            }
        }
    }

    private void open(Display display) {
        Screen next = new Screen(display);
        next.setOnCancelListener(this);
        try {
            next.show();
            screen = next;
        } catch (WindowManager.InvalidDisplayException e) {
            Log.w("NuWorld", "second display: " + e.getMessage());
        }
    }

    @Override
    public void onCancel(DialogInterface dialog) {
        main.post(this);
    }

    @Override
    public void onDisplayAdded(int id) {
        main.post(this);
    }

    @Override
    public void onDisplayRemoved(int id) {
        main.post(this);
    }

    @Override
    public void onDisplayChanged(int id) {
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        surface(holder.getSurface(), width, height);
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        surface(null, 0, 0);
    }

    private final class Screen extends Presentation {
        Screen(Display display) {
            super(activity, display);
        }

        @Override
        protected void onCreate(Bundle state) {
            super.onCreate(state);
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                    | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS
                    | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            getWindow().setBackgroundDrawable(new ColorDrawable(Color.BLACK));
            SurfaceView view = new SurfaceView(getContext());
            view.setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
            view.getHolder().addCallback(NuWorldLower.this);
            setContentView(view);
        }
    }
}
