// SPDX-License-Identifier: MIT
//
// NBA JAM Recomp for Android TV (NVIDIA Shield and the like): the browser build in one full-screen WebView.
// (android-tv/README.md)
//
// The browser build (make web -> dist/web, bundled as assets/www) is served at https://appassets.androidplatform.net/
// by shouldInterceptRequest: a secure origin (the Gamepad API, IndexedDB, WebAssembly streaming, WebTransport) with no
// server. The page is opened with ?roms=roms/<name>.zip,... for every ROM ZIP the app knows; /roms/<name> is answered
// by the app: from its folder on the device (Android/data/<package>/files/roms, which adb can fill), else downloaded
// from the address this APK was built with (BuildConfig.ROM_URLS, from a file that is never committed) and kept in
// that folder. The page itself skips a ZIP it already has in IndexedDB, so a download happens once.
//
// What an Android TV WebView does with input, as the OpenOMF spike measured on a Shield with a DualShock 4
// (openomf-browser, tools/android-tv-spike/README.md):
//   - Gamepad buttons and sticks go to the Gamepad API only (no DOM key events), with a "standard" mapping, as long as
//     the activity passes them on to the WebView: this activity never takes a gamepad event.
//   - A DualShock 4's Share button is KEYCODE_BACK and never reaches the Gamepad API (nor does PS): the game's pad
//     shortcut Back+Start cannot work. Back (Share, or the remote's Back) is Escape here: the pause menu in a game,
//     "back" in the menus. Held, it leaves the app.
//   - A key the page leaves unhandled comes back from Android as a "fallback" key (an Escape becomes a Back, a pad's
//     A a DPAD_CENTER). The spike once turned its own Escape back into Back, Escape, Back... about 110 times a second.
//     Every fallback key is dropped here.
//   - The remote's D-pad and centre arrive in the page as arrow keys and Enter (the launcher and menus answer them);
//     its Menu and Play/Pause keys are F1 (the pause menu).
//   - Audio starts without a click (setMediaPlaybackRequiresUserGesture(false)).
package io.github.venkamikaze.nbajamtv;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.AssetFileDescriptor;
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.util.Base64;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.webkit.ConsoleMessage;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;
import android.widget.Toast;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FilterInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

public class MainActivity extends Activity {
    static final String TAG = "NbaTv";
    static final String HOST = "appassets.androidplatform.net";
    static final String ORIGIN = "https://" + HOST;
    static final long BACK_HOLD_MS = 1000;
    static final int PICK_FILES = 1;

    private WebView web;
    private FrameLayout root;
    private View customView;
    private WebChromeClient.CustomViewCallback customViewCallback;
    private ValueCallback<Uri[]> fileCallback;
    private SharedPreferences prefs;
    private File romDir;

    private long backDownAt = -1;
    private boolean backHoldFired;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        prefs = getSharedPreferences("nbatv", MODE_PRIVATE);
        File base = getExternalFilesDir(null); // Android/data/<package>/files: adb can push there
        romDir = new File(base != null ? base : getFilesDir(), "roms");
        if (!romDir.isDirectory() && !romDir.mkdirs()) { Log.w(TAG, "cannot create " + romDir); }
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        immersive();

        WebView.setWebContentsDebuggingEnabled(true); // chrome://inspect from a computer on the same adb connection
        root = new FrameLayout(this);
        web = new WebView(this);
        root.addView(web, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        setContentView(root);

        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setDatabaseEnabled(true);
        s.setMediaPlaybackRequiresUserGesture(false);
        s.setTextZoom(100);
        s.setSupportZoom(false);
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(false);
        // a relay on the LAN as ws://HOST:PORT/vnet from the https page
        s.setMixedContentMode(WebSettings.MIXED_CONTENT_ALWAYS_ALLOW);
        s.setUserAgentString(s.getUserAgentString() + " NbaJamTv/" + BuildConfig.VERSION_NAME);

        web.setWebViewClient(new Client());
        web.setWebChromeClient(new Chrome());
        web.setFocusable(true);
        web.setFocusableInTouchMode(true);
        web.requestFocus();

        handleIntent(getIntent());
        web.loadUrl(startUrl());
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        if (handleIntent(intent)) { web.loadUrl(startUrl()); }
    }

    // Settings from adb, kept (never logged):
    //   adb shell am start -n io.github.venkamikaze.nbajamtv/.MainActivity --es relay wss://HOST/vnet
    //   ... --es rom_user NAME --es rom_pass PASSWORD   (HTTP basic authentication for the ROM downloads)
    //   ... --es game nbajamte   (boot that game; "" for the launcher)
    //   ... --es perf 1          (show where the time goes, over the picture; 0 to hide)
    //   ... --es idleskip 0      (run the CPUs' idle loops in full: slower, for comparison; 1 to skip again)
    // Returns whether anything changed.
    private boolean handleIntent(Intent intent) {
        if (intent == null) { return false; }
        boolean changed = false;
        SharedPreferences.Editor ed = prefs.edit();
        for (String k : new String[] { "relay", "rom_user", "rom_pass", "game", "perf", "idleskip" }) {
            String v = intent.getStringExtra(k);
            if (v != null) { ed.putString(k, v.trim()); changed = true; Log.i(TAG, "setting " + k + " changed"); }
        }
        ed.apply();
        return changed;
    }

    // index.html with the ROMs to fetch (the configured ones and those in the folder), the relay and the game
    private String startUrl() {
        Set<String> names = new LinkedHashSet<>();
        for (String u : BuildConfig.ROM_URLS) { names.add(fileName(u)); }
        File[] here = romDir.listFiles();
        if (here != null) {
            for (File f : here) {
                if (f.isFile() && f.getName().toLowerCase(Locale.ROOT).endsWith(".zip")) { names.add(f.getName()); }
            }
        }
        StringBuilder q = new StringBuilder("?tv=1");
        List<String> roms = new ArrayList<>();
        for (String n : names) { roms.add("roms/" + enc(n)); }
        if (!roms.isEmpty()) { q.append("&roms=").append(String.join(",", roms)); }
        String relay = prefs.getString("relay", "");
        if (!relay.isEmpty()) { q.append("&relay=").append(enc(relay)); }
        String game = prefs.getString("game", "");
        if (!game.isEmpty()) { q.append("&game=").append(enc(game)); }
        if ("1".equals(prefs.getString("perf", ""))) { q.append("&perf=1"); }
        if ("0".equals(prefs.getString("idleskip", ""))) { q.append("&idleskip=0"); }
        Log.i(TAG, "start: " + names.size() + " ROM ZIP(s) " + names + (relay.isEmpty() ? ", no relay" : ", relay set"));
        return ORIGIN + "/index.html" + q;
    }

    private static String enc(String s) {
        try { return URLEncoder.encode(s, "UTF-8"); } catch (Exception e) { return s; }
    }

    private static String fileName(String url) {
        String p = Uri.parse(url).getLastPathSegment();
        return p == null || p.isEmpty() ? "rom.zip" : p.replaceAll("[/\\\\:*?\"<>|]", "_");
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) { immersive(); }
    }

    @SuppressWarnings("deprecation")
    private void immersive() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    // The page saves NVRAM and the settings to IndexedDB when it is hidden (visibilitychange): onPause lets it.
    @Override
    protected void onPause() { super.onPause(); web.onPause(); }

    @Override
    protected void onResume() { super.onResume(); web.onResume(); immersive(); }

    @Override
    protected void onDestroy() { web.destroy(); super.onDestroy(); }

    // ---- Keys --------------------------------------------------------------------------------------------------

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int code = e.getKeyCode();
        if ((e.getFlags() & KeyEvent.FLAG_FALLBACK) != 0) {
            // made by Android from a key the page did not handle: the original already went to the page
            if (e.getAction() == KeyEvent.ACTION_UP) { Log.d(TAG, "fallback " + KeyEvent.keyCodeToString(code) + " dropped"); }
            return true;
        }
        if (code == KeyEvent.KEYCODE_BACK) { return handleBack(e); }
        if (code == KeyEvent.KEYCODE_MENU || code == KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE) {
            // the remote's Menu or Play/Pause: F1, the pause menu (it toggles in a game)
            if (e.getAction() == KeyEvent.ACTION_UP) { tap(KeyEvent.KEYCODE_F1, 59); }
            return true;
        }
        // everything else as it is: gamepads to the Gamepad API, the remote's D-pad and centre to the page as keys
        return super.dispatchKeyEvent(e);
    }

    private boolean handleBack(KeyEvent e) {
        if (customView != null) { return super.dispatchKeyEvent(e); } // leaves the page's full screen
        if (e.getAction() == KeyEvent.ACTION_DOWN) {
            if (e.getRepeatCount() == 0) { backDownAt = e.getDownTime(); backHoldFired = false; }
            if (!backHoldFired && e.getEventTime() - backDownAt >= BACK_HOLD_MS) {
                backHoldFired = true;
                Log.i(TAG, "Back held: leaving");
                finish();
            }
            return true;
        }
        if (e.getAction() == KeyEvent.ACTION_UP) {
            boolean held = backHoldFired || (backDownAt >= 0 && e.getEventTime() - backDownAt >= BACK_HOLD_MS);
            backDownAt = -1;
            if (held) {
                if (!backHoldFired) { finish(); }
                backHoldFired = false;
                return true;
            }
            tap(KeyEvent.KEYCODE_ESCAPE, 1); // the pause menu in a game; back in the menus
        }
        return true;
    }

    // A key press and release into the WebView, as from a keyboard: the page gets keydown and keyup.
    private void tap(int keyCode, int scanCode) {
        long t = SystemClock.uptimeMillis();
        for (int action : new int[] { KeyEvent.ACTION_DOWN, KeyEvent.ACTION_UP }) {
            web.dispatchKeyEvent(new KeyEvent(t, action == KeyEvent.ACTION_DOWN ? t : t + 1, action, keyCode, 0, 0,
                    KeyCharacterMap.VIRTUAL_KEYBOARD, scanCode, KeyEvent.FLAG_FROM_SYSTEM, InputDevice.SOURCE_KEYBOARD));
        }
        Log.d(TAG, "sent " + KeyEvent.keyCodeToString(keyCode));
    }

    // ---- The asset server and the ROM ZIPs ---------------------------------------------------------------------

    private class Client extends WebViewClient {
        @Override
        public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest req) {
            Uri u = req.getUrl();
            if (!"https".equals(u.getScheme()) || !HOST.equals(u.getHost())) { return null; }
            String path = u.getPath() == null ? "/" : u.getPath();
            if (path.endsWith("/")) { path += "index.html"; }
            if (path.contains("..")) { return status(400, "Bad Request"); }
            if (path.startsWith("/roms/")) { return rom(path.substring(6)); }
            try {
                return asset("www" + path, mime(path));
            } catch (IOException ex) {
                Log.w(TAG, "404 " + path);
                return status(404, "Not Found");
            }
        }

        @Override
        public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest req) {
            return false; // every link stays in the WebView
        }
    }

    private WebResourceResponse asset(String asset, String mime) throws IOException {
        Map<String, String> h = new HashMap<>();
        h.put("Cache-Control", "no-cache");
        InputStream in;
        try {
            AssetFileDescriptor fd = getAssets().openFd(asset); // stored uncompressed (noCompress): a known length
            h.put("Content-Length", Long.toString(fd.getLength()));
            in = fd.createInputStream();
        } catch (IOException compressed) {
            byte[] b = readAll(getAssets().open(asset));
            h.put("Content-Length", Integer.toString(b.length));
            in = new ByteArrayInputStream(b);
        }
        return new WebResourceResponse(mime, mime.startsWith("text/") ? "utf-8" : null, 200, "OK", h, in);
    }

    // /roms/NAME: the copy in the app's folder, else a download from the configured address of that name, passed on
    // to the page as it arrives and kept in the folder once complete. Runs on a WebView network thread.
    private WebResourceResponse rom(String rawName) {
        String name = Uri.decode(rawName);
        if (name.isEmpty() || name.contains("/")) { return status(400, "Bad Request"); }
        File have = new File(romDir, name);
        Map<String, String> h = new HashMap<>();
        h.put("Cache-Control", "no-store");
        if (have.isFile() && have.length() > 0) {
            try {
                h.put("Content-Length", Long.toString(have.length()));
                Log.i(TAG, "ROM " + name + ": from the app's folder");
                return new WebResourceResponse("application/zip", null, 200, "OK", h, new FileInputStream(have));
            } catch (IOException ex) {
                Log.w(TAG, "ROM " + name + ": " + ex);
            }
        }
        String url = null;
        for (String u : BuildConfig.ROM_URLS) { if (fileName(u).equals(name)) { url = u; } }
        if (url == null) { return status(404, "Not Found"); }
        try {
            HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
            c.setConnectTimeout(8000);
            c.setReadTimeout(30000);
            String user = prefs.getString("rom_user", ""), pass = prefs.getString("rom_pass", "");
            if (!user.isEmpty()) {
                c.setRequestProperty("Authorization", "Basic " + Base64.encodeToString(
                        (user + ":" + pass).getBytes(StandardCharsets.UTF_8), Base64.NO_WRAP));
            }
            int code = c.getResponseCode();
            if (code != 200) {
                c.disconnect();
                Log.w(TAG, "ROM " + name + ": the download answered HTTP " + code);
                return status(502, "Download failed (HTTP " + code + ")");
            }
            long length = c.getContentLengthLong();
            if (length > 0) { h.put("Content-Length", Long.toString(length)); }
            Log.i(TAG, "ROM " + name + ": downloading" + (length > 0 ? " " + length + " bytes" : ""));
            File part = new File(romDir, name + ".part");
            return new WebResourceResponse("application/zip", null, 200, "OK", h,
                    new KeepStream(c.getInputStream(), part, have, length, c));
        } catch (IOException ex) {
            Log.w(TAG, "ROM " + name + ": the download failed: " + ex.getClass().getSimpleName());
            return status(502, "Download failed (" + ex.getClass().getSimpleName() + ")");
        }
    }

    // Passes the download on and writes it to `part`; renamed to `done` once all of it (`length`, if known) arrived.
    private static class KeepStream extends FilterInputStream {
        private final File part, done;
        private final long length;
        private final HttpURLConnection conn;
        private OutputStream out;
        private long got;
        private boolean closed;

        KeepStream(InputStream in, File part, File done, long length, HttpURLConnection conn) {
            super(in);
            this.part = part; this.done = done; this.length = length; this.conn = conn;
            try { out = new FileOutputStream(part); } catch (IOException ex) { out = null; }
        }

        @Override
        public int read() throws IOException {
            byte[] one = new byte[1];
            int n = read(one, 0, 1);
            return n < 0 ? -1 : one[0] & 0xff;
        }

        @Override
        public int read(byte[] b, int off, int len) throws IOException {
            int n = super.read(b, off, len);
            if (n > 0) {
                got += n;
                if (out != null) {
                    try { out.write(b, off, n); } catch (IOException ex) { out = null; part.delete(); }
                }
            } else if (n < 0) {
                finish(true);
            }
            return n;
        }

        @Override
        public void close() throws IOException {
            finish(false);
            super.close();
        }

        private void finish(boolean eof) {
            if (closed) { return; }
            closed = true;
            try { if (out != null) { out.close(); } } catch (IOException ignored) { out = null; }
            conn.disconnect();
            if (eof && out != null && got > 0 && (length <= 0 || got == length) && part.renameTo(done)) {
                Log.i(TAG, "ROM " + done.getName() + ": kept (" + got + " bytes)");
            } else {
                part.delete();
            }
        }
    }

    private static WebResourceResponse status(int code, String why) {
        return new WebResourceResponse("text/plain", "utf-8", code, why, new HashMap<String, String>(),
                new ByteArrayInputStream((code + " " + why + "\n").getBytes(StandardCharsets.UTF_8)));
    }

    private static byte[] readAll(InputStream in) throws IOException {
        try (InputStream i = in) {
            ByteArrayOutputStream o = new ByteArrayOutputStream();
            byte[] buf = new byte[65536];
            for (int n; (n = i.read(buf)) > 0; ) { o.write(buf, 0, n); }
            return o.toByteArray();
        }
    }

    static String mime(String path) {
        String p = path.toLowerCase(Locale.ROOT);
        int dot = p.lastIndexOf('.');
        switch (dot < 0 ? "" : p.substring(dot + 1)) {
            case "html": return "text/html";
            case "js": return "text/javascript";
            case "css": return "text/css";
            case "json": return "application/json";
            case "wasm": return "application/wasm";
            case "png": return "image/png";
            case "svg": return "image/svg+xml";
            case "zip": return "application/zip";
            default: return "application/octet-stream";
        }
    }

    // ---- The page's console, full screen and file picker -------------------------------------------------------

    private class Chrome extends WebChromeClient {
        @Override
        public boolean onConsoleMessage(ConsoleMessage m) {
            Log.i(TAG, "console." + m.messageLevel().name().toLowerCase(Locale.ROOT) + ": " + m.message());
            return true;
        }

        @Override
        public void onShowCustomView(View view, CustomViewCallback callback) {
            if (customView != null) { callback.onCustomViewHidden(); return; }
            customView = view;
            customViewCallback = callback;
            root.addView(view, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT));
            view.requestFocus();
        }

        @Override
        public void onHideCustomView() {
            if (customView == null) { return; }
            root.removeView(customView);
            customView = null;
            if (customViewCallback != null) { customViewCallback.onCustomViewHidden(); }
            customViewCallback = null;
            web.requestFocus();
        }

        // "Add ROM ZIPs..." on the start panel (the remote's centre on it): the system's document picker, where the
        // TV has one (a USB drive, a network share)
        @Override
        public boolean onShowFileChooser(WebView view, ValueCallback<Uri[]> callback, FileChooserParams params) {
            if (fileCallback != null) { fileCallback.onReceiveValue(null); }
            fileCallback = callback;
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("*/*");
            i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
            try {
                startActivityForResult(i, PICK_FILES);
                return true;
            } catch (ActivityNotFoundException ex) {
                fileCallback = null;
                Toast.makeText(MainActivity.this, "No file picker on this device: copy the ZIPs with adb (see the README)",
                        Toast.LENGTH_LONG).show();
                return false;
            }
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != PICK_FILES) { super.onActivityResult(request, result, data); return; }
        ValueCallback<Uri[]> cb = fileCallback;
        fileCallback = null;
        if (cb == null) { return; }
        Uri[] picked = null;
        if (result == RESULT_OK && data != null) {
            if (data.getClipData() != null) { // several files
                picked = new Uri[data.getClipData().getItemCount()];
                for (int i = 0; i < picked.length; i++) { picked[i] = data.getClipData().getItemAt(i).getUri(); }
            } else if (data.getData() != null) {
                picked = new Uri[] { data.getData() };
            }
        }
        cb.onReceiveValue(picked);
    }
}
