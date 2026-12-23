
import os
from dotenv import load_dotenv
from supabase import create_client

load_dotenv()

url = os.getenv("SUPABASE_URL")
key = os.getenv("SUPABASE_KEY")

if not url or not key:
    raise SystemExit(
        "Missing SUPABASE_URL or SUPABASE_KEY in .env"
    )

try:
    supabase = create_client(url, key)

    result = (
        supabase.table("bus_telemetry")
        .select("id")
        .limit(1)
        .execute()
    )

    print("SUCCESS: Connected to Supabase!")
    print("Telemetry table is accessible.")
    print("Existing rows returned:", len(result.data))

except Exception as exc:
    print("Supabase connection/query failed:")
    print(type(exc).__name__, str(exc))
