package org.libre.mobile.renderer;

import android.app.Activity;
import android.os.Bundle;
import android.widget.TextView;

public class PluginMainActivity extends Activity {
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        TextView tv = new TextView(this);
        tv.setText("Libre Mobile Universal Engine v2.60 (org.libre.mobile.renderer) installed.");
        setContentView(tv);
    }
}
