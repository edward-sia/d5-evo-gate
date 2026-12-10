package com.newhaven.bench;

import android.annotation.SuppressLint;
import android.bluetooth.*;
import android.bluetooth.le.*;
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.ParcelUuid;
import android.os.SystemClock;
import java.util.ArrayDeque;
import java.util.Arrays;
import java.util.Collections;
import java.util.UUID;
import java.util.function.Consumer;

// One instance per attempt. The worker handler serializes GATT, TLS and teardown.
// Every Bluetooth operation is inside run(), or separately guarded during close.
@SuppressLint("MissingPermission")
final class BenchLink extends BluetoothGattCallback {
    private static final UUID SERVICE = UUID.fromString("92021860-b1b9-4554-90bd-579882a31220");
    private static final UUID INPUT = UUID.fromString("92021861-b1b9-4554-90bd-579882a31220");
    private static final UUID OUTPUT = UUID.fromString("92021862-b1b9-4554-90bd-579882a31220");
    private static final UUID CCC = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");
    private final Context context;
    private final Handler worker;
    private final Consumer<String> finished;
    private final long start = SystemClock.elapsedRealtime();
    private final ArrayDeque<byte[]> writes = new ArrayDeque<>();
    private BluetoothLeScanner scanner;
    private BluetoothGatt gatt;
    private BluetoothGattCharacteristic input;
    private ProbeTLS tls;
    private int limit, sending = 1, receiving = 1;
    private boolean closed, discovering, writing, subscribed;
    private long authenticatedMs;
    private final Runnable timeout = () -> finish("Timed out waiting for the bench.");

    BenchLink(Context context, Handler worker, boolean small, Consumer<String> finished) {
        this.context = context;
        this.worker = worker;
        this.finished = finished;
        limit = small ? 20 : 244;
    }

    private interface Action { void perform() throws Exception; }

    private void run(Action action) {
        if (closed) return;
        try { action.perform(); }
        catch (SecurityException error) { finish("Bluetooth permission required."); }
        catch (Exception error) {
            Throwable cause = error;
            while (cause.getCause() != null && cause.getCause() != cause) cause = cause.getCause();
            finish("Test failed. " + (cause.getMessage() == null ? cause.getClass().getSimpleName() : cause.getMessage()));
        }
    }

    private static void require(boolean ok, String message) {
        if (!ok) throw new IllegalStateException(message);
    }

    void start(PhoneIdentity identity, boolean wrongPin) {
        run(() -> {
            tls = identity.session(wrongPin);
            BluetoothAdapter adapter = context.getSystemService(BluetoothManager.class).getAdapter();
            require(adapter != null && adapter.isEnabled(), "Turn on Bluetooth.");
            scanner = adapter.getBluetoothLeScanner();
            require(scanner != null, "Scanner unavailable.");
            worker.postDelayed(timeout, 95000);
            scanner.startScan(Collections.singletonList(new ScanFilter.Builder()
                    .setServiceUuid(new ParcelUuid(SERVICE)).build()),
                    new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), scan);
        });
    }

    private final ScanCallback scan = new ScanCallback() {
        @Override public void onScanFailed(int error) {
            worker.post(() -> { if (gatt == null) finish("Scan failed (" + error + ")."); });
        }
        @Override public void onScanResult(int type, ScanResult result) {
            worker.post(() -> run(() -> {
                if (gatt != null) return;
                scanner.stopScan(this);
                scanner = null;
                gatt = result.getDevice().connectGatt(context, false, BenchLink.this,
                        BluetoothDevice.TRANSPORT_LE, BluetoothDevice.PHY_LE_1M_MASK, worker);
                require(gatt != null, "Connection unavailable.");
            }));
        }
    };

    @Override public void onConnectionStateChange(BluetoothGatt device, int status, int state) {
        run(() -> {
            if (state == BluetoothProfile.STATE_DISCONNECTED || status != BluetoothGatt.GATT_SUCCESS) {
                finish("Disconnected before acknowledgement (" + status + ").");
            } else if (state == BluetoothProfile.STATE_CONNECTED && !device.requestMtu(247)) {
                discover(device, 20);
            }
        });
    }

    @Override public void onMtuChanged(BluetoothGatt device, int mtu, int status) {
        run(() -> discover(device, status == BluetoothGatt.GATT_SUCCESS ? mtu - 3 : 20));
    }

    private void discover(BluetoothGatt device, int available) {
        if (discovering) return;
        discovering = true;
        limit = Math.min(limit, available);
        require(limit >= 20 && device.discoverServices(), "Cannot start discovery.");
    }

    @Override public void onServicesDiscovered(BluetoothGatt device, int status) {
        run(() -> {
            BluetoothGattService service = device.getService(SERVICE);
            require(status == 0 && service != null, "Bench service missing.");
            input = service.getCharacteristic(INPUT);
            BluetoothGattCharacteristic output = service.getCharacteristic(OUTPUT);
            require(input != null && output != null && device.setCharacteristicNotification(output, true),
                    "Bench channels unavailable.");
            BluetoothGattDescriptor descriptor = output.getDescriptor(CCC);
            require(descriptor != null, "Indication descriptor missing.");
            byte[] value = BluetoothGattDescriptor.ENABLE_INDICATION_VALUE;
            boolean started;
            if (Build.VERSION.SDK_INT >= 33) started = device.writeDescriptor(descriptor, value) == BluetoothStatusCodes.SUCCESS;
            else started = descriptor.setValue(value) && device.writeDescriptor(descriptor);
            require(started, "Subscription failed.");
        });
    }

    @Override public void onDescriptorWrite(BluetoothGatt device, BluetoothGattDescriptor descriptor, int status) {
        run(() -> {
            require(!subscribed && status == 0 && CCC.equals(descriptor.getUuid()), "Subscription rejected.");
            subscribed = true;
            writes.add(new byte[]{0, 0, (byte) limit});
            enqueue(tls.receive(new byte[0]));
        });
    }

    private void enqueue(byte[] bytes) {
        for (int offset = 0; offset < bytes.length; offset += limit - 2) {
            require(sending < 65535 && writes.size() < 512, "Output limit exceeded.");
            int size = Math.min(limit - 2, bytes.length - offset);
            byte[] frame = new byte[size + 2];
            frame[0] = (byte) (sending >> 8);
            frame[1] = (byte) sending++;
            System.arraycopy(bytes, offset, frame, 2, size);
            writes.add(frame);
        }
        sendNext();
    }

    private void sendNext() {
        if (writing || writes.isEmpty()) return;
        byte[] frame = writes.remove();
        int type = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT;
        if (Build.VERSION.SDK_INT >= 33) writing = gatt.writeCharacteristic(input, frame, type) == BluetoothStatusCodes.SUCCESS;
        else {
            input.setWriteType(type);
            writing = input.setValue(frame) && gatt.writeCharacteristic(input);
        }
        require(writing, "Write failed.");
    }

    @Override public void onCharacteristicWrite(BluetoothGatt device, BluetoothGattCharacteristic channel, int status) {
        run(() -> {
            require(writing && status == 0 && INPUT.equals(channel.getUuid()), "Write rejected.");
            writing = false;
            sendNext();
        });
    }

    @Override public void onCharacteristicChanged(BluetoothGatt device, BluetoothGattCharacteristic channel) {
        if (Build.VERSION.SDK_INT < 33) receive(channel, channel.getValue());
    }

    @Override public void onCharacteristicChanged(BluetoothGatt device, BluetoothGattCharacteristic channel, byte[] bytes) {
        receive(channel, bytes);
    }

    private void receive(BluetoothGattCharacteristic channel, byte[] bytes) {
        run(() -> {
            require(subscribed && OUTPUT.equals(channel.getUuid()) && bytes != null &&
                    bytes.length >= 3 && bytes.length <= limit, "Invalid indication.");
            int sequence = (Byte.toUnsignedInt(bytes[0]) << 8) | Byte.toUnsignedInt(bytes[1]);
            require(sequence == receiving++, "Out-of-order indication.");
            enqueue(tls.receive(Arrays.copyOfRange(bytes, 2, bytes.length)));
            long elapsed = SystemClock.elapsedRealtime() - start;
            if (tls.established() && authenticatedMs == 0) authenticatedMs = elapsed;
            if (tls.acknowledged()) finish("Authenticated in " + authenticatedMs + " ms. Acknowledged in " +
                    elapsed + " ms total (" + limit + "-byte frames).");
        });
    }

    void finish(String message) {
        if (closed) return;
        closed = true;
        worker.removeCallbacks(timeout);
        try { if (scanner != null) scanner.stopScan(scan); } catch (RuntimeException ignored) {}
        try { if (gatt != null) gatt.disconnect(); } catch (RuntimeException ignored) {}
        try { if (gatt != null) gatt.close(); } catch (RuntimeException ignored) {}
        writes.clear();
        tls = null;
        finished.accept(message);
    }
}
