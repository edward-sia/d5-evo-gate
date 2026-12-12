package com.newhaven.gate.core.data.bluetooth;

import android.annotation.SuppressLint;
import android.bluetooth.*;
import android.content.Context;
import android.location.LocationManager;
import android.os.Build;
import android.os.Handler;
import android.os.ParcelUuid;
import com.newhaven.gate.core.data.identity.DeviceIdentity;
import com.newhaven.gate.core.data.transport.AccessTLS;
import com.newhaven.gate.core.domain.Access;
import com.newhaven.gate.core.domain.GateAccess.Outcome;
import com.newhaven.gate.core.domain.GateAccess;
import java.util.UUID;
import java.util.function.Consumer;

@SuppressLint("MissingPermission")
final class AccessClient extends BluetoothGattCallback implements GateAccess.Exchange {
    private static final UUID SERVICE = UUID.fromString("92021860-b1b9-4554-90bd-579882a31220");
    private static final UUID INPUT = UUID.fromString("92021861-b1b9-4554-90bd-579882a31220");
    private static final UUID OUTPUT = UUID.fromString("92021862-b1b9-4554-90bd-579882a31220");
    private static final UUID CCC = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");
    private final Context context;
    private final Handler worker;
    private final Consumer<Outcome> finished;
    private final Access.Request request;
    private final DeviceIdentity identity;
    private final GattFrames frames = new GattFrames();
    private final GateDiscovery discovery;
    private BluetoothGatt gatt;
    private BluetoothGattCharacteristic input;
    private AccessTLS tls;

    private boolean closed, discovering, writing, subscribed;
    private volatile boolean cancelled;
    private final Runnable scanTimeout = () -> finish("Gate unavailable. Move closer and check that the controller supports device access.");
    private final Runnable timeout = () -> finish("The gate did not respond in time.");

    AccessClient(Context context, Handler worker, GateDiscovery discovery, DeviceIdentity identity,
                 Access.Request request, Consumer<Outcome> finished) {
        this.context = context;
        this.worker = worker;
        this.discovery = discovery;
        this.identity = identity;
        this.finished = finished;
        this.request = request;
    }

    public int operation() { return request.operation(); }

    private interface Action { void perform() throws Exception; }

    private void run(Action action) {
        if (closed || cancelled) return;
        try { action.perform(); }
        catch (SecurityException error) { finish("Bluetooth permission required."); }
        catch (Exception error) {
            Throwable cause = error;
            while (cause.getCause() != null && cause.getCause() != cause) cause = cause.getCause();
            if (cause instanceof java.security.cert.CertificateException) {
                finish("Gate identity mismatch");
            } else if (error instanceof javax.net.ssl.SSLException) {
                disconnected();
            } else {
                finish(error.getMessage() == null ? "Could not connect to the gate." : error.getMessage());
            }
        }
    }

    private void disconnected() {
        finish(request.operation() == Access.STATUS ? "Access unconfirmed · Ask your Admin" : "Connection lost");
    }

    private static void require(boolean ok, String message) {
        if (!ok) throw new IllegalStateException(message);
    }

    public void start() {
        run(() -> {
            tls = identity.connect(request);
            if (Build.VERSION.SDK_INT >= 28 && Build.VERSION.SDK_INT < 31)
                require(context.getSystemService(LocationManager.class).isLocationEnabled(),
                        "Turn on Location for Bluetooth scanning on this Android version.");
            BluetoothAdapter adapter = context.getSystemService(BluetoothManager.class).getAdapter();
            require(adapter != null && adapter.isEnabled(), "Turn on Bluetooth.");
            worker.postDelayed(scanTimeout, 15000);
            discovery.await(adapter, new ParcelUuid(SERVICE), device -> run(() -> {
                worker.removeCallbacks(scanTimeout);
                connect(device);
            }), this::finish);
        });
    }

    private void connect(BluetoothDevice device) {
        worker.postDelayed(timeout, 95000);
        gatt = device.connectGatt(context, false, this, BluetoothDevice.TRANSPORT_LE,
                BluetoothDevice.PHY_LE_1M_MASK, worker);
        require(gatt != null, "Connection unavailable.");
    }

    @Override public void onConnectionStateChange(BluetoothGatt device, int status, int state) {
        run(() -> {
            if (state == BluetoothProfile.STATE_DISCONNECTED || status != BluetoothGatt.GATT_SUCCESS) {
                disconnected();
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
        require(frames.negotiate(available) && device.discoverServices(), "Cannot start discovery.");
    }

    @Override public void onServicesDiscovered(BluetoothGatt device, int status) {
        run(() -> {
            BluetoothGattService service = device.getService(SERVICE);
            require(status == 0 && service != null, "This controller needs device-access firmware.");
            input = service.getCharacteristic(INPUT);
            BluetoothGattCharacteristic output = service.getCharacteristic(OUTPUT);
            require(input != null && output != null && device.setCharacteristicNotification(output, true),
                    "Device-access channels unavailable.");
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
            frames.subscribe();
            enqueue(tls.receive(new byte[0]));
        });
    }

    private void enqueue(byte[] bytes) {
        frames.enqueue(bytes);
        sendNext();
    }

    private void sendNext() {
        if (cancelled || writing || frames.isEmpty()) return;
        byte[] frame = frames.remove();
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
            byte[] payload = frames.payload(subscribed && OUTPUT.equals(channel.getUuid()), bytes);
            enqueue(tls.receive(payload));
            if (tls.receipt() != null) finish(null);
        });
    }

    public void cancel() {
        cancelled = true;
        worker.post(() -> finish("Connection closed."));
    }

    private void finish(String message) {
        if (closed) return;
        closed = true;
        worker.removeCallbacks(scanTimeout);
        worker.removeCallbacks(timeout);
        try { if (gatt != null) gatt.disconnect(); } catch (RuntimeException ignored) {}
        try { if (gatt != null) gatt.close(); } catch (RuntimeException ignored) {}
        frames.clear();
        Access.Reply receipt = tls == null ? null : tls.receipt();
        Outcome outcome = Outcome.finish(request, receipt, message, tls != null && tls.sent());
        tls = null;
        if (receipt != null && !cancelled) discovery.idle();
        else discovery.stop();
        finished.accept(outcome);
    }
}
