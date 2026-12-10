package com.newhaven.gate;

import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.le.*;
import android.os.Handler;
import android.os.ParcelUuid;
import android.os.SystemClock;
import java.util.Collections;
import java.util.function.Consumer;

// The ESP32 advertises again only after it has reset the previous session.
// Reuse a short-lived scan across requests to avoid Android's scan-start limit.
// All mutable state is owned by the same worker as AccessClient.
@SuppressLint("MissingPermission")
final class GateDiscovery {
    private final Handler worker;
    private final Runnable expire = this::stop;
    private BluetoothLeScanner scanner;
    private ScanCallback callback;
    private long requestedAt;
    private Consumer<BluetoothDevice> ready;
    private Consumer<String> failed;

    GateDiscovery(Handler worker) { this.worker = worker; }

    void await(BluetoothAdapter adapter, ParcelUuid service, Consumer<BluetoothDevice> ready,
               Consumer<String> failed) {
        worker.removeCallbacks(expire);
        requestedAt = SystemClock.elapsedRealtimeNanos();
        this.ready = ready;
        this.failed = failed;
        if (callback != null) return;
        scanner = adapter.getBluetoothLeScanner();
        if (scanner == null) throw new IllegalStateException("Scanner unavailable.");
        callback = new ScanCallback() {
            @Override public void onScanResult(int type, ScanResult result) {
                worker.post(() -> {
                    if (callback != this || GateDiscovery.this.ready == null ||
                            result.getTimestampNanos() < requestedAt) return;
                    Consumer<BluetoothDevice> connect = GateDiscovery.this.ready;
                    clearRequest();
                    connect.accept(result.getDevice());
                });
            }

            @Override public void onScanFailed(int error) {
                worker.post(() -> {
                    if (callback != this) return;
                    Consumer<String> report = GateDiscovery.this.failed;
                    stop();
                    if (report != null) report.accept("Scan failed (" + error + ").");
                });
            }
        };
        scanner.startScan(Collections.singletonList(new ScanFilter.Builder().setServiceUuid(service).build()),
                new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), callback);
    }

    private void clearRequest() {
        ready = null;
        failed = null;
    }

    void idle() {
        clearRequest();
        worker.removeCallbacks(expire);
        worker.postDelayed(expire, 10000);
    }

    void stop() {
        worker.removeCallbacks(expire);
        clearRequest();
        try { if (callback != null) scanner.stopScan(callback); } catch (RuntimeException ignored) {}
        callback = null;
        scanner = null;
    }
}
