"""Smoke tests: models load and the API answers. Run: python -m pytest tests"""
import sys
from pathlib import Path

from fastapi.testclient import TestClient

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "backend"))
from main import app  # noqa: E402

client = TestClient(app)


def test_health_and_dashboard():
    assert client.get("/health").json() == {"status": "ok"}
    assert "Smart Bus Management" in client.get("/dashboard").text


def test_eta():
    r = client.post("/predict/eta", json={"start_point": 2037, "end_point": 2038,
                    "direction": 2, "segment": 39, "hour": 8, "day_of_week": 4})
    assert r.status_code == 200
    assert r.json()["predicted_travel_time_seconds"] > 0


def test_driver():
    r = client.post("/predict/driver", json={"mean_acceleration": 0.2,
                    "acceleration_std": 0.3, "harsh_braking_count": 0,
                    "sudden_acceleration_count": 0, "speed_variation": 2,
                    "harsh_turn_count": 0})
    assert r.status_code == 200
    assert r.json()["predicted_driver_class"] in {"Excellent", "Good", "Moderate", "Poor"}


def test_rejects_bad_hour():
    r = client.post("/predict/eta", json={"start_point": 1, "end_point": 2,
                    "direction": 1, "segment": 1, "hour": 24, "day_of_week": 0})
    assert r.status_code == 422


def test_live_connected(monkeypatch):
    import main
    monkeypatch.setattr(main, "read_atom_state", lambda: {"buses": [], "platforms": [], "events": []})
    assert client.get("/api/live").json()["connected"] is True


def test_live_disconnected(monkeypatch):
    import main
    def fail():
        raise OSError("unreachable")
    monkeypatch.setattr(main, "read_atom_state", fail)
    assert client.get("/api/live").json() == {"connected": False}
