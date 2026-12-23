import os
import uuid
from datetime import datetime, timezone

from dotenv import load_dotenv
from flask import Flask, jsonify, request
from supabase import create_client

load_dotenv()
SUPABASE_URL = os.getenv("SUPABASE_URL")
SUPABASE_KEY = os.getenv("SUPABASE_KEY")

if not SUPABASE_URL or not SUPABASE_KEY:
    raise SystemExit("Missing SUPABASE_URL or SUPABASE_KEY in .env")

supabase = create_client(SUPABASE_URL, SUPABASE_KEY)
app = Flask(__name__)


def number_or_none(value):
    if value is None or value == "":
        return None
    try:
        return float(value)
    except (ValueError, TypeError):
        return None


def integer_or_none(value):
    number = number_or_none(value)
    return int(number) if number is not None else None


@app.get("/health")
def health():
    return jsonify({"ok": True, "service": "bus telemetry receiver"})


@app.post("/telemetry")
def receive_telemetry():
    packet = request.get_json(silent=True)
    if not isinstance(packet, dict):
        return jsonify({"ok": False, "error": "Expected a JSON object"}), 400

    bus_id = packet.get("bus_id")
    if not isinstance(bus_id, str) or not bus_id.strip() or len(bus_id.strip()) > 32:
        return jsonify({"ok": False, "error": "Invalid bus_id"}), 400

    record = {
        "packet_id": str(uuid.uuid4()),
        "bus_id": bus_id.strip(),
        "recorded_at": str(packet["timestamp"]) if packet.get("timestamp") is not None else None,
        "gps_valid": packet.get("gps_valid"),
        "latitude": number_or_none(packet.get("latitude")),
        "longitude": number_or_none(packet.get("longitude")),
        "speed_kmph": number_or_none(packet.get("speed_kmph")),
        "passenger_count": integer_or_none(packet.get("passenger_count")),
        "accel_x": number_or_none(packet.get("accel_x")),
        "accel_y": number_or_none(packet.get("accel_y")),
        "accel_z": number_or_none(packet.get("accel_z")),
        "satellites": integer_or_none(packet.get("satellites")),
        "raw_payload": packet,
    }

    try:
        supabase.table("bus_telemetry").insert(record).execute()
    except Exception as exc:
        app.logger.exception("Supabase insert failed")
        return jsonify({"ok": False, "error": "Supabase insert failed", "detail": str(exc)}), 502

    return jsonify({"ok": True, "bus_id": bus_id, "stored": True}), 201


if __name__ == "__main__":
    # Listen on the laptop's Wi-Fi interface too, so the Atom S3 can reach it.
    app.run(host="0.0.0.0", port=5000, debug=False)
