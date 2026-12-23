
import os
import json
import time
import requests
from dotenv import load_dotenv
from supabase import create_client

load_dotenv()

SUPABASE_URL = os.getenv("SUPABASE_URL")
SUPABASE_KEY = os.getenv("SUPABASE_KEY")

ATOM_LOG_URL = "http://192.168.4.1:8080/download/jsonl"
SYNC_INTERVAL = 30
BATCH_SIZE = 100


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


if not SUPABASE_URL or not SUPABASE_KEY:
    raise SystemExit("Missing Supabase credentials in .env")

supabase = create_client(SUPABASE_URL, SUPABASE_KEY)


def sync_once():
    response = requests.get(ATOM_LOG_URL, timeout=60)
    response.raise_for_status()

    records = []
    invalid = 0

    for line_number, line in enumerate(
        response.text.splitlines(), start=1
    ):
        if not line.strip():
            continue

        try:
            packet = json.loads(line)

            if not isinstance(packet, dict):
                raise ValueError("Record must be a JSON object")

            bus_id = packet.get("bus_id")
            if not bus_id:
                raise ValueError("Missing bus_id")

            records.append({
                "packet_id": f"sd-jsonl-line-{line_number}",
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
                "passenger_count": integer_or_none(
                    packet.get("passenger_count")
                ),
                "accel_x": number_or_none(packet.get("accel_x")),
                "accel_y": number_or_none(packet.get("accel_y")),
                "accel_z": number_or_none(packet.get("accel_z")),
                "satellites": integer_or_none(
                    packet.get("satellites")
                ),
                "raw_payload": packet,
            })

        except (ValueError, TypeError):
            invalid += 1

    for start in range(0, len(records), BATCH_SIZE):
        batch = records[start:start + BATCH_SIZE]

        supabase.table("bus_telemetry").upsert(
            batch, on_conflict="packet_id"
        ).execute()

    print(
        f"Sync OK | records processed: {len(records)}"
        f" | invalid lines: {invalid}"
    )


if __name__ == "__main__":
    print("Automatic bus-log sync started. Press Ctrl+C to stop.")

    while True:
        try:
            sync_once()
        except Exception as exc:
            print(f"Sync failed; will retry: {type(exc).__name__}: {exc}")

        time.sleep(SYNC_INTERVAL)
	