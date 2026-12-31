package cash.kotia.mobile;

import android.os.Bundle;
import android.view.WindowManager;
import org.qtproject.qt.android.bindings.QtActivity;

public final class WalletActivity extends QtActivity {
    @Override
    public void onCreate(Bundle state) {
        // Keep screenshots and the recent-apps thumbnail off for release builds.
        if ((getApplicationInfo().flags & android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) == 0) {
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        }
        super.onCreate(state);
    }
}
