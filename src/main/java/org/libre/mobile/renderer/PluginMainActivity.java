package org.libre.mobile.renderer;

import android.app.Activity;
import android.graphics.Color;
import android.graphics.Typeface;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.LinearLayout;
import android.widget.TextView;

public class PluginMainActivity extends Activity {
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setBackgroundColor(Color.parseColor("#14110F"));
        int pad = (int) (28 * getResources().getDisplayMetrics().density);
        root.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("LibreMobile Engine v3.80");
        title.setTextColor(Color.parseColor("#FFB870"));
        title.setTextSize(22f);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        TextView body = new TextView(this);
        body.setText(
                "\nRenderer plugin installed (arm64-v8a).\n\n" +
                "Open LibreLauncher, ZalithLauncher, FCL, or MojoLauncher, " +
                "go to Video / Renderer settings, and select:\n\n" +
                "LibreMobile Engine v3.80 (GL 4.6 / Vulkan 1.4)\n\n" +
                "Package: org.libre.mobile.renderer\n" +
                "License: LGPL-3.0-only"
        );
        body.setTextColor(Color.parseColor("#EDE0D4"));
        body.setTextSize(15f);
        body.setGravity(Gravity.CENTER);
        root.addView(body);

        setContentView(root);
    }
}
