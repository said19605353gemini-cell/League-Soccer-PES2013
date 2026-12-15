package com.leaguesoccer.game;

import android.content.res.AssetManager;
import android.os.Bundle;
import android.view.WindowManager;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.InputStreamReader;
import java.util.Locale;
import org.libsdl.app.SDLActivity;

public class LeagueSoccerActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        extractBundledAssetsIfNeeded();
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    public void setRenderResolution(final int width, final int height) {
        if (width <= 0 || height <= 0) {
            return;
        }
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (mSurface != null && mSurface.getHolder() != null) {
                    mSurface.getHolder().setFixedSize(width, height);
                }
            }
        });
    }

    private void extractBundledAssetsIfNeeded() {
        File targetRoot = getFilesDir();
        File stamp = new File(targetRoot, ".assets_version");
        String expected = String.valueOf(BuildConfig.VERSION_CODE);
        try {
            File uiDir = new File(targetRoot, "ui");
            if (stamp.exists() && uiDir.exists()) {
                try (BufferedReader br = new BufferedReader(new InputStreamReader(new FileInputStream(stamp)))) {
                    String current = br.readLine();
                    if (expected.equals(current)) {
                        return;
                    }
                }
            }
            AssetManager am = getAssets();
            String[] topDirs = { "football.config", "online_config.json", "certs", "databases", "locale", "media", "ui" };
            for (String item : topDirs) {
                copyAssetRecursive(am, item, new File(targetRoot, item));
            }
            try (FileOutputStream fos = new FileOutputStream(stamp)) {
                fos.write(expected.getBytes());
            }
        } catch (Exception e) {
            e.printStackTrace();
        }
    }

    private static boolean isLikelyAssetFile(String path) {
        String lower = path.toLowerCase(Locale.US);
        int dot = lower.lastIndexOf('.');
        if (dot < 0 || dot < lower.lastIndexOf('/')) {
            return false;
        }
        String ext = lower.substring(dot);
        return ext.equals(".ktx2") || ext.equals(".png") || ext.equals(".jpg") || ext.equals(".jpeg")
            || ext.equals(".wav") || ext.equals(".mp3") || ext.equals(".ogg") || ext.equals(".anim")
            || ext.equals(".ase") || ext.equals(".object") || ext.equals(".ttf") || ext.equals(".sqlite")
            || ext.equals(".json") || ext.equals(".config") || ext.equals(".pem") || ext.equals(".txt")
            || ext.equals(".glsl") || ext.equals(".xml") || ext.equals(".csv") || ext.equals(".util")
            || ext.equals(".shd") || ext.equals(".frag") || ext.equals(".vert")
            || ext.equals(".glb") || ext.equals(".gltf")
            || ext.equals(".rml") || ext.equals(".rcss") || ext.equals(".ini");
    }

    private void copyAssetRecursive(AssetManager am, String assetPath, File outFile) {
        try {
            if (!isLikelyAssetFile(assetPath)) {
                String[] children = am.list(assetPath);
                if (children != null && children.length > 0) {
                    if (!outFile.exists() && !outFile.mkdirs()) {
                        return;
                    }
                    for (String child : children) {
                        copyAssetRecursive(am, assetPath + "/" + child, new File(outFile, child));
                    }
                    return;
                }
            }

            File parent = outFile.getParentFile();
            if (parent != null && !parent.exists()) {
                parent.mkdirs();
            }
            try (InputStream in = am.open(assetPath);
                 OutputStream out = new FileOutputStream(outFile)) {
                byte[] buf = new byte[65536];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                }
            }
        } catch (Exception ignored) {
        }
    }
}
