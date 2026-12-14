package com.leaguesoccer.game;

import android.content.res.AssetManager;
import android.os.Bundle;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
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
    }

    private void extractBundledAssetsIfNeeded() {
        File targetRoot = getFilesDir();
        File stamp = new File(targetRoot, ".assets_version");
        String expected = String.valueOf(BuildConfig.VERSION_CODE);
        try {
            if (stamp.exists()) {
                try (BufferedReader br = new BufferedReader(new InputStreamReader(new FileInputStream(stamp)))) {
                    String current = br.readLine();
                    if (expected.equals(current)) {
                        return;
                    }
                }
            }
            AssetManager am = getAssets();
            String[] topDirs = { "football.config", "online_config.json", "certs", "databases", "locale", "media" };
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

    private void copyAssetRecursive(AssetManager am, String assetPath, File outFile) {
        try {
            String[] children = am.list(assetPath);
            if (children != null && children.length > 0) {
                if (!outFile.exists() && !outFile.mkdirs()) {
                    return;
                }
                for (String child : children) {
                    copyAssetRecursive(am, assetPath + "/" + child, new File(outFile, child));
                }
            } else {
                File parent = outFile.getParentFile();
                if (parent != null && !parent.exists()) {
                    parent.mkdirs();
                }
                try (InputStream in = am.open(assetPath);
                     OutputStream out = new FileOutputStream(outFile)) {
                    byte[] buf = new byte[16384];
                    int n;
                    while ((n = in.read(buf)) > 0) {
                        out.write(buf, 0, n);
                    }
                }
            }
        } catch (Exception ignored) {
        }
    }
}
