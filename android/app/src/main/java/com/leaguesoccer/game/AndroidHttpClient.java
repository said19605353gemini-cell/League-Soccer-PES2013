package com.leaguesoccer.game;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;

public final class AndroidHttpClient {
    private AndroidHttpClient() {}

    // Returns [statusCodeString, responseBody, errorMessage]
    public static String[] request(String method, String urlStr, String body, String bearerToken) {
        HttpURLConnection conn = null;
        try {
            URL url = new URL(urlStr);
            conn = (HttpURLConnection) url.openConnection();
            conn.setConnectTimeout(8000);
            conn.setReadTimeout(8000);
            conn.setInstanceFollowRedirects(true);
            String m = (method != null && !method.isEmpty()) ? method.toUpperCase() : "GET";
            if ("PATCH".equals(m)) {
                conn.setRequestMethod("POST");
                conn.setRequestProperty("X-HTTP-Method-Override", "PATCH");
            } else {
                conn.setRequestMethod(m);
            }
            conn.setRequestProperty("User-Agent", "LeagueSoccer/0.7.0");
            conn.setRequestProperty("Content-Type", "application/json; charset=utf-8");
            conn.setRequestProperty("Accept", "application/json");
            if (bearerToken != null && !bearerToken.isEmpty()) {
                conn.setRequestProperty("Authorization", "Bearer " + bearerToken);
            }

            if ((body != null && !body.isEmpty()) || "POST".equals(m) || "PATCH".equals(m) || "PUT".equals(m)) {
                conn.setDoOutput(true);
                byte[] bytes = (body != null ? body : "").getBytes(StandardCharsets.UTF_8);
                conn.setFixedLengthStreamingMode(bytes.length);
                try (OutputStream os = conn.getOutputStream()) {
                    os.write(bytes);
                }
            }

            int status = conn.getResponseCode();
            InputStream is = (status >= 400) ? conn.getErrorStream() : conn.getInputStream();
            String respText = "";
            if (is != null) {
                try (InputStream stream = is; ByteArrayOutputStream bos = new ByteArrayOutputStream()) {
                    byte[] buf = new byte[8192];
                    int n;
                    while ((n = stream.read(buf)) > 0) {
                        bos.write(buf, 0, n);
                    }
                    respText = bos.toString(StandardCharsets.UTF_8.name());
                }
            }
            return new String[] { String.valueOf(status), respText, "" };
        } catch (Exception e) {
            String msg = e.getClass().getSimpleName() + ": " + (e.getMessage() != null ? e.getMessage() : "");
            return new String[] { "0", "", msg };
        } finally {
            if (conn != null) {
                conn.disconnect();
            }
        }
    }
}
