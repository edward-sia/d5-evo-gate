package com.newhaven.gate.core.data.bluetooth;

import java.util.function.Consumer;

final class ScanRequest<T> {
    private long requestedAt;
    private Consumer<T> ready;
    private Consumer<String> failed;

    void await(long now, Consumer<T> ready, Consumer<String> failed) {
        requestedAt = now;
        this.ready = ready;
        this.failed = failed;
    }

    boolean waiting() { return ready != null; }
    Consumer<String> failure() { return failed; }

    Consumer<T> take(long timestamp) {
        if (timestamp < requestedAt) return null;
        Consumer<T> connect = ready;
        clear();
        return connect;
    }

    void clear() {
        ready = null;
        failed = null;
    }
}
