package com.crashwoc.nuworld;

import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.media.AudioAttributes;
import android.net.Uri;
import android.os.Bundle;
import android.os.Process;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.provider.Settings;
import android.view.DisplayCutout;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLControllerManager;
import org.libsdl.app.SDLSurface;

import java.io.IOException;
import java.io.InputStream;
import java.net.URL;

import javax.net.ssl.HttpsURLConnection;

public class NuWorldActivity extends SDLActivity {
    private static final String SAVE = "save";
    private static final int NONE = -1, UNKNOWN = -2;
    private static final float SWIPE_DP = 32;

    private final NuWorldLower lower = new NuWorldLower(this);
    private int resume = NONE;

    private static native int save();

    private static native void margins(int left, int top, int right, int bottom);

    private static native boolean fetched(long body, byte[] part, int size, long total);

    static int fetch(String url, String agent, int timeout, boolean file, long body) throws IOException {
        HttpsURLConnection http = (HttpsURLConnection) new URL(url).openConnection();
        try {
            http.setConnectTimeout(timeout);
            http.setReadTimeout(timeout);
            http.setRequestProperty("User-Agent", agent);
            http.setRequestProperty("Accept-Encoding", "identity");
            int status = http.getResponseCode();
            if (status < 0) {
                throw new IOException("no HTTP answer");
            }
            if (file && status != 200) {
                return status;
            }
            InputStream in = status < 400 ? http.getInputStream() : http.getErrorStream();
            byte[] part = new byte[16384];
            for (int n; in != null && (n = in.read(part)) >= 0;) {
                if (!fetched(body, part, n, http.getContentLengthLong())) {
                    return -1;
                }
            }
            return status;
        } finally {
            http.disconnect();
        }
    }

    private boolean debuggable() {
        return (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
    }

    String[] updates() {
        return debuggable() ? getIntent().getStringArrayExtra("updates") : new String[0];
    }

    boolean trusted() {
        return getPackageManager().canRequestPackageInstalls();
    }

    boolean trust() {
        return open(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName())));
    }

    boolean install() {
        Uri file = Uri.parse("content://" + getPackageName() + ".update/" + NuWorldUpdateFile.NAME);
        return open(new Intent(Intent.ACTION_VIEW).setDataAndType(file, NuWorldUpdateFile.TYPE)
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK
                        | Intent.FLAG_ACTIVITY_CLEAR_TASK));
    }

    private boolean open(Intent intent) {
        try {
            startActivity(intent);
            return true;
        } catch (ActivityNotFoundException e) {
            return false;
        }
    }

    void vibrate(int strength, int time) {
        Vibrator phone = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        if (strength > 0) {
            phone.vibrate(VibrationEffect.createOneShot(time, strength),
                    new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).build());
        } else {
            phone.cancel();
        }
    }

    private static void margins(WindowInsets insets, int most) {
        Insets swipe = Insets.max(insets.getSystemGestureInsets(), insets.getMandatorySystemGestureInsets());
        DisplayCutout cutout = insets.getDisplayCutout();
        Insets hole = cutout == null ? Insets.NONE : Insets.of(cutout.getSafeInsetLeft(), cutout.getSafeInsetTop(),
                cutout.getSafeInsetRight(), cutout.getSafeInsetBottom());
        margins(Math.max(hole.left, Math.min(swipe.left, most)), Math.max(hole.top, Math.min(swipe.top, most)),
                Math.max(hole.right, Math.min(swipe.right, most)), Math.max(hole.bottom, Math.min(swipe.bottom, most)));
    }

    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new SDLSurface(context) {
            @Override
            public WindowInsets onApplyWindowInsets(View view, WindowInsets insets) {
                WindowInsets all = getRootWindowInsets();
                margins(all != null ? all : insets, Math.round(SWIPE_DP * getResources().getDisplayMetrics().density));
                return super.onApplyWindowInsets(view, insets);
            }
        };
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    @Override
    protected String[] getArguments() {
        String[] args = getIntent().getStringArrayExtra("args");
        if (debuggable() && args != null) {
            return args;
        }
        return resume != NONE ? new String[] { "--resume", String.valueOf(resume) } : super.getArguments();
    }

    @Override
    protected void onCreate(Bundle state) {
        resume = state != null ? state.getInt(SAVE, NONE) : NONE;
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    @Override
    protected void onStart() {
        super.onStart();
        if (!mBrokenLibraries) {
            lower.start(debuggable() && getIntent().getBooleanExtra("lower", false));
        }
    }

    @Override
    protected void onStop() {
        lower.stop();
        super.onStop();
    }

    @Override
    public void onConfigurationChanged(Configuration now) {
        super.onConfigurationChanged(now);
        lower.run();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        InputDevice pad = event.getDevice();
        if (mBrokenLibraries || event.getKeyCode() != KeyEvent.KEYCODE_BACK || pad == null
                || !SDLControllerManager.isDeviceSDLJoystick(pad.getId())
                || !pad.hasKeys(KeyEvent.KEYCODE_BUTTON_SELECT)[0]) {
            return super.dispatchKeyEvent(event);
        }
        if (event.getAction() == KeyEvent.ACTION_DOWN) {
            onNativeKeyDown(KeyEvent.KEYCODE_BACK);
        } else if (event.getAction() == KeyEvent.ACTION_UP) {
            onNativeKeyUp(KeyEvent.KEYCODE_BACK);
        }
        return true;
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        int save = mBrokenLibraries ? UNKNOWN : save();
        state.putInt(SAVE, save != UNKNOWN ? save : resume);
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        Process.killProcess(Process.myPid());
    }
}
