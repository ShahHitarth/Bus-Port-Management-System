
import os
import json
import hashlib
import requests
from dotenv import load_dotenv
from supabase import create_client

load_dotenv()

SUPABASE_URL = os.getenv("SUPABASE_URL")
SUPABASE_KEY = os.getenv("SUPABASE_KEY")

ATOM_LOG_URL = "http://192.168.4.1:8080/download/jsonl"

if not SUPABASE_URL or not SUPABASE_KEY:
    raise SystemExit("Missing Supabase credentials in .env")

supabase = create_client(SUPABASE_URL, SUPABASE_KEY)


def number_or_none(value):
    if value is None or value == "":
        return None
    try:
        return float(value)
    except (ValueError, TypeError):
        return None


def sync_logs():
    print("Downloading telemetry history from Atom S3...")

    response = requests.get(ATOM_LOG_URL, timeout=60)
    response.raise_for_status()

    records = []
    invalid_lines = 0

    for line_number, line in enumerate(
        response.text.splitlines(), start=1
    ):
        if not line.strip():
            continue

        try:
            packet = json.loads(line)

            if not isinstance(packet, dict):
                raise ValueError("JSON record is not an object")

            bus_id = packet.get("bus_id")
            if not bus_id:
                raise ValueError("Missing bus_id")

            # Stable across retries for an append-only log.
            packet_id = f"sd-jsonl-line-{line_number}"

            record = {
                "packet_id": packet_id,
                "bus_id": str(bus_id),
                "recorded_at": (
                    str(packet["timestamp"])
                    if packet.get("timestamp") is not None
                    else None
                ),
                "gps_valid": packet.get("gps_valid"),
                "latitude": number_or_none(packet.get("latitude")),
                "longitude": number_or_none(packet.get("longitude")),
                "speed_kmph": number_or_none(packet.get("speed_kmph")),
                "passenger_count": (
                    int(packet["passenger_count"])
                    if packet.get("passenger_count") is not None
                    else None
                ),
                "accel_x": number_or_none(packet.get("accel_x")),
                "accel_y": number_or_none(packet.get("accel_y")),
                "accel_z": number_or_none(packet.get("accel_z")),
                "satellites": (
                    int(packet["satellites"])
                    if packet.get("satellites") is not None
                    else None
                ),
                "raw_payload": packet,
            }

            records.append(record)

        except (ValueError, TypeError, json.JSONDecodeError) as exc:
            invalid_lines += 1
            print(f"Skipping invalid line {line_number}: {exc}")

    if not records:
        print("No valid telemetry records found.")
        print("Invalid lines:", invalid_lines)
        return

    print(f"Valid records found: {len(records)}")
    print("Uploading to Supabase...")

    uploaded = 0

    # Upload in batches; upsert makes retries idempotent
    # while packet_id remains stable.
    for start in range(0, len(records), 100):
        batch = records[start:start + 100]

        result = (
            supabase.table("bus_telemetry")
            .upsert(batch, on_conflict="packet_id")
            .execute()
        )

        uploaded += len(batch)
        print(f"Processed {uploaded}/{len(records)} records")

    print("Sync completed.")
    print("Records processed:", uploaded)
    print("Invalid lines:", invalid_lines)


if __name__ == "__main__":
    sync_logs()
