package com.newhaven.gate.navigation;

public enum Page {
    HOME, SETTINGS, PHONE, REQUEST, ADVANCED, SETUP, DEVICES, DEVICE, ADD, REVIEW, LEGACY;

    public Page parent(Page codeOrigin) {
        return switch (this) {
            case PHONE, DEVICES, LEGACY -> Page.SETTINGS;
            case ADVANCED -> Page.PHONE;
            case SETUP -> Page.ADVANCED;
            case REQUEST -> codeOrigin;
            case DEVICE, REVIEW, ADD -> Page.DEVICES;
            default -> Page.HOME;
        };
    }

    public String backLabel() {
        return switch (this) {
            case SETTINGS -> "Settings";
            case PHONE -> "This phone";
            case ADVANCED -> "Advanced";
            case DEVICES -> "Devices";
            default -> "Gate";
        };
    }
}
