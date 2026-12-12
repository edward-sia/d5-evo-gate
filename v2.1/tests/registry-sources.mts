import { resolve } from "node:path";

export const registrySources = [
  "domain/label.cpp", "domain/registry_state.cpp", "application/registry.cpp",
  "application/ped_reservation.cpp", "infrastructure/record_codec.cpp", "infrastructure/verified_records.cpp",
].map(name => resolve(import.meta.dirname, "../firmware/lib/gate_access/src", name));
