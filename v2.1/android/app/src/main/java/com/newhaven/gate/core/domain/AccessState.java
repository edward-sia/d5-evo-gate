package com.newhaven.gate.core.domain;

import static com.newhaven.gate.core.domain.Access.*;

import java.util.LinkedHashMap;
import java.util.Map;

public final class AccessState {
    private final Map<String, Device> devices = new LinkedHashMap<>();
    private int role = NONE;
    private long revision, token;
    private boolean grace;
    private boolean legacyAvailable;
    private int next;

    public int role() { return role; }
    public long revision() { return revision; }
    public long token() { return token; }
    public boolean grace() { return grace; }

    public void clear() {
        role = NONE;
        revision = token = 0;
        grace = false;
        legacyAvailable = false;
        devices.clear();
        next = 0;
    }

    public boolean owner() { return role == OWNER; }
    public boolean canPulse() { return token != 0 && (owner() || role == TENANT); }
    public boolean complete() { return owner() && next == END; }
    public boolean hasLegacyControl() { return owner() && legacyAvailable; }
    public boolean canShowLegacy() { return complete() && legacyAvailable; }
    public int cursor() { return next; }
    public int count() { return devices.size(); }

    public Iterable<Device> roster() {
        if (!complete()) throw new IllegalStateException("Refresh devices");
        return java.util.Collections.unmodifiableCollection(devices.values());
    }

    public Device find(String id) { return complete() ? devices.get(id) : null; }

    public enum Review { ADD, EXISTING, FULL }

    public Review review(Enrollment request) {
        if (!complete()) throw new IllegalStateException("Refresh devices");
        if (find(hex(request.id())) != null) return Review.EXISTING;
        return count() >= MAX_TENANTS ? Review.FULL : Review.ADD;
    }

    public static boolean mayStart(int pending, int operation) {
        return pending == 0 || operation == STATUS || operation == LIST;
    }

    public boolean matchesChange(int operation, String target, long previous, boolean enabled) {
        if (!complete() || previous <= 0) return false;
        if (operation == SET_LEGACY) {
            return target.isEmpty() && canShowLegacy() && grace == enabled &&
                    (revision == previous || revision == previous + 1);
        }
        if (target.length() != 64 || revision != previous + 1) return false;
        Device device = find(target);
        if (operation == DELETE) return device == null;
        return (operation == GRANT || operation == SET_ENABLED) && device != null &&
                device.generation() == revision && device.enabled() == enabled;
    }

    public void accept(Request request, Reply reply) {
        if (reply.result() != OK) {
            clear();
            return;
        }
        if (request.operation() == LIST && request.cursor() != 0) {
            if (!owner() || next != request.cursor() || revision != reply.revision() ||
                    grace != reply.grace() || legacyAvailable != reply.legacyAvailable()) {
                clear();
                throw new IllegalArgumentException("List changed · Refresh devices");
            }
        } else {
            clear();
        }
        role = reply.role();
        revision = reply.revision();
        grace = reply.grace();
        legacyAvailable = reply.legacyAvailable();
        token = reply.token();
        if (request.operation() == LIST) {
            for (Device device : reply.devices()) {
                if (devices.put(hex(device.id()), device) != null || devices.size() > MAX_TENANTS) {
                    clear();
                    throw new IllegalArgumentException("Invalid device list");
                }
            }
            next = reply.next();
        }
    }
}
