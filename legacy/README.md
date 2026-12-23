# Legacy telemetry viewer (earlier iteration)

A Streamlit + Supabase telemetry viewer written before the current (v2) firmware. It is kept for reference and **does not connect to the v2 bus port out of the box**:

| Script | What it expects | v2 firmware |
|---|---|---|
| `sync_bus_logs.py`, `auto_sync_bus.py` | `GET /download/jsonl` on the AtomS3 | Not served |
| `telemetry_receiver.py` | Data POSTed to `/telemetry` on the laptop | Not sent |
| (no script here) | Reads `GET /api/state` | This is what v2 serves |

`dashboard.py` shows whatever is already in the Supabase `bus_telemetry` table. It has no ETA or ML features.

```bash
pip install -r requirements.txt
cp .env.example .env     # add your own keys
streamlit run dashboard.py
```
