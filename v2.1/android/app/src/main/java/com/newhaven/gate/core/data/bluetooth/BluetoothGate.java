package com.newhaven.gate.core.data.bluetooth;

import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Handler;
import androidx.core.content.ContextCompat;
import com.newhaven.gate.core.data.identity.DeviceIdentity;
import com.newhaven.gate.core.domain.GateAccess;

public final class BluetoothGate implements GateAccess {
    private final Context context;
    private final Handler worker;
    private final GateDiscovery discovery;

    public BluetoothGate(Context context, Handler worker) {
        this.context = context;
        this.worker = worker;
        discovery = new GateDiscovery(worker);
    }

    public Phone load(boolean replace) throws Exception {
        DeviceIdentity identity = DeviceIdentity.load(context, replace);
        return new Phone(identity.gateId(), identity.phoneId(), identity.request(), identity.scope(),
                (request, finished) -> new AccessClient(context, worker, discovery, identity, request, finished));
    }

    public boolean hasPermissions() {
        for (String permission : BlePermissionPolicy.requiredRuntimePermissions(Build.VERSION.SDK_INT))
            if (ContextCompat.checkSelfPermission(context, permission) != PackageManager.PERMISSION_GRANTED) return false;
        return true;
    }

    public void stop() { discovery.stop(); }
}
