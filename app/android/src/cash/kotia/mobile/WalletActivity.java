package cash.kotia.mobile;

import android.Manifest;
import android.app.ActivityManager;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.WindowManager;
import org.qtproject.qt.android.bindings.QtActivity;

public final class WalletActivity extends QtActivity {
    private boolean resumed;
    private boolean nodeRunning;

    @Override
    public void onCreate(Bundle state) {
        // Keep screenshots and the recent-apps thumbnail off for release builds.
        if ((getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) == 0) {
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        }
        super.onCreate(state);
    }

    @Override
    protected void onResume() {
        super.onResume();
        resumed = true;
        if (nodeRunning) startSyncService();
    }

    @Override
    protected void onPause() {
        resumed = false;
        super.onPause();
    }

    // Called by the Qt node controller on process start and exit.
    public void setNodeRunning(boolean running) {
        runOnUiThread(() -> {
            nodeRunning = running;
            if (running) {
                if (resumed) startSyncService();
            } else {
                stopService(new Intent(this, SyncService.class));
            }
        });
    }

    public int nodeCacheMiB() {
        ActivityManager manager = getSystemService(ActivityManager.class);
        ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
        manager.getMemoryInfo(memory);
        if (manager.isLowRamDevice() || memory.lowMemory) return 96;

        final long mib = 1024L * 1024;
        // Leave headroom for the OS, block index, Qt UI and wallet.
        long spareMiB = Math.max(0, memory.availMem - memory.threshold) / mib;
        return (int) Math.max(96, Math.min(512, Math.min(memory.totalMem / mib / 8, spareMiB / 4)));
    }

    private void startSyncService() {
        try {
            startForegroundService(new Intent(this, SyncService.class));
        } catch (IllegalStateException | SecurityException error) {
            Log.w("qKotia", "Background sync is unavailable until the app returns to the foreground", error);
            return;
        }
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            SharedPreferences preferences = getSharedPreferences("sync", MODE_PRIVATE);
            if (!preferences.getBoolean("asked_for_notifications", false)) {
                preferences.edit().putBoolean("asked_for_notifications", true).apply();
                requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 1);
            }
        }
    }
}
