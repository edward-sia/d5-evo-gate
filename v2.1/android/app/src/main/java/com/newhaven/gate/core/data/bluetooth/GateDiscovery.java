package com.newhaven.gate.core.data.bluetooth;

import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.le.*;
import android.os.Handler;
import android.os.ParcelUuid;
import android.os.SystemClock;
import java.util.Collections;
import java.util.function.Consumer;

@SuppressLint("MissingPermission")
final class GateDiscovery {
    private final Handler worker;
    private final Runnable expire = this::stop;
    private BluetoothLeScanner scanner;
    private ScanCallback callback;
    private final ScanRequest<BluetoothDevice> request = new ScanRequest<>();

    GateDiscovery(Handler worker) { this.worker = worker; }

    void await(BluetoothAdapter adapter, ParcelUuid service, Consumer<BluetoothDevice> ready,
               Consumer<String> failed) {
        worker.removeCallbacks(expire);
        request.await(SystemClock.elapsedRealtimeNanos(), ready, failed);
        if (callback != null) return;
        scanner = adapter.getBluetoothLeScanner();
        if (scanner == null) throw new IllegalStateException("Scanner unavailable.");
        callback = new ScanCallback() {
            @Override public void onScanResult(int type, ScanResult result) {
                worker.post(() -> {
                    if (callback != this || !request.waiting()) return;
                    Consumer<BluetoothDevice> connect = request.take(result.getTimestampNanos());
                    if (connect != null) connect.accept(result.getDevice());
                });
            }

            @Override public void onScanFailed(int error) {
                worker.post(() -> {
                    if (callback != this) return;
                    Consumer<String> report = request.failure();
                    stop();
                    if (report != null) report.accept("Scan failed (" + error + ").");
                });
            }
        };
        scanner.startScan(Collections.singletonList(new ScanFilter.Builder().setServiceUuid(service).build()),
                new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), callback);
    }

    void idle() {
        request.clear();
        worker.removeCallbacks(expire);
        worker.postDelayed(expire, 10000);
    }

    void stop() {
        worker.removeCallbacks(expire);
        request.clear();
        try { if (callback != null) scanner.stopScan(callback); } catch (RuntimeException ignored) {}
        callback = null;
        scanner = null;
    }
}
