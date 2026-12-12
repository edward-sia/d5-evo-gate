package com.newhaven.gate;

import static com.newhaven.gate.AccessProtocol.*;

import java.util.LinkedHashMap;
import java.util.Map;

// Only authenticated responses populate this in-memory view. A list becomes
// actionable after every page has arrived at the same registry revision.
final class AccessState {
    private final Map<String, Device> devices = new LinkedHashMap<>();
    int role = NONE;
    long revision, token;
    boolean grace;
    private boolean legacyAvailable;
    private int next;

    void clear() {
        role = NONE;
        revision = token = 0;
        grace = false;
        legacyAvailable = false;
        devices.clear();
        next = 0;
    }

    boolean owner() { return role == OWNER; }
    boolean canPulse() { return token != 0 && (owner() || role == TENANT); }
    boolean complete() { return owner() && next == END; }
    boolean hasLegacyControl() { return owner() && legacyAvailable; }
    boolean canShowLegacy() { return complete() && legacyAvailable; }
    int cursor() { return next; }
    int count() { return devices.size(); }

    Iterable<Device> roster() {
        if (!complete()) throw new IllegalStateException("Refresh devices");
        return devices.values();
    }

    Device find(String id) { return complete() ? devices.get(id) : null; }

    enum Review { ADD, EXISTING, FULL }

    Review review(Enrollment request) {
        if (!complete()) throw new IllegalStateException("Refresh devices");
        if (find(hex(request.id())) != null) return Review.EXISTING;
        return count() >= MAX_TENANTS ? Review.FULL : Review.ADD;
    }

    static boolean mayStart(int pending, int operation) {
        return pending == 0 || operation == STATUS || operation == LIST;
    }

    // A later revision could include a delete and re-grant of the same key.
    // Only report the observed state at the expected transition. Never replay.
    boolean matchesChange(int operation, String target, long previous, boolean enabled) {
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

    void accept(Request request, Reply reply) {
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

    static String resultMessage(int result) {
        return switch (result) {
            case DENIED -> "Access unavailable · Ask your Admin";
            case STALE -> "Access changed · Check access again";
            case INVALID -> "Invalid request";
            case FULL -> "Capacity reached";
            case REVOKED -> "Key unavailable";
            case BUSY -> "Gate busy · Check gate";
            case STORAGE -> "Storage error · Check access";
            case CONFLICT -> "Conflict · Check access";
            default -> "Unexpected gate response";
        };
    }

    static String uncertain(int operation) {
        return operation == PED
                ? "Delivery uncertain. Check the gate before making another request."
                : "Change unconfirmed · Refresh devices";
    }
}
