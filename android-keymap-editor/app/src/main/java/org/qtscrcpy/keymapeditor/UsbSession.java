package org.qtscrcpy.keymapeditor;

import android.os.Handler;
import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.json.JSONObject;

final class UsbSession implements AutoCloseable {
    interface Listener {
        void packet(JSONObject message);
        void disconnected();
    }

    private static final int MAX_PACKET = 1024 * 1024;
    private final Socket socket = new Socket();
    private final ExecutorService writer = Executors.newSingleThreadExecutor();
    private volatile boolean closed;

    UsbSession(int port, String token, Handler ui, Listener listener) {
        new Thread(() -> {
            try {
                socket.connect(new InetSocketAddress("127.0.0.1", port), 3000);
                write(new JSONObject().put("op", "hello").put("token", token).toString());
                BufferedInputStream stream = new BufferedInputStream(socket.getInputStream());
                ByteArrayOutputStream line = new ByteArrayOutputStream();
                for (int value; (value = stream.read()) != -1;) {
                    if (value == '\n') {
                        JSONObject packet = new JSONObject(line.toString("UTF-8"));
                        ui.post(() -> {
                            if (!closed) listener.packet(packet);
                        });
                        line.reset();
                    } else {
                        if (line.size() >= MAX_PACKET) throw new IOException("Packet too large");
                        line.write(value);
                    }
                }
            } catch (Exception ignored) {
                // The foreground service reports and releases the session.
            } finally {
                if (!closed) ui.post(listener::disconnected);
            }
        }, "qtscrcpy-usb-reader").start();
    }

    private void write(String packet) throws IOException {
        byte[] line = (packet + "\n").getBytes(StandardCharsets.UTF_8);
        if (line.length > MAX_PACKET) throw new IOException("Packet too large");
        socket.getOutputStream().write(line);
        socket.getOutputStream().flush();
    }

    void send(JSONObject packet) {
        if (closed) return;
        final String payload = packet.toString();
        writer.execute(() -> {
            try {
                write(payload);
            } catch (IOException error) {
                try { socket.close(); } catch (IOException ignored) { }
            }
        });
    }

    @Override public void close() {
        closed = true;
        writer.shutdownNow();
        try { socket.close(); } catch (IOException ignored) { }
    }
}
