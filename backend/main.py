import json
import os
import urllib.request
from pathlib import Path

import joblib
import pandas as pd
from fastapi import FastAPI, HTTPException
from fastapi.responses import FileResponse
from pydantic import BaseModel, Field

# Bus port controller (AtomS3). Override with the ATOM_URL environment variable.
ATOM_URL = os.getenv("ATOM_URL", "http://192.168.4.1:8080")

# Project folders
PROJECT_DIR = Path(__file__).resolve().parent.parent
MODELS_DIR = PROJECT_DIR / "models"

ETA_MODEL_PATH = MODELS_DIR / "bus_segment_travel_time_model.joblib"
DRIVER_MODEL_PATH = MODELS_DIR / "driver_behaviour_model.joblib"

app = FastAPI(
    title="Smart Bus Management AI API",
    description="Bus ETA prediction and driver behaviour classification",
    version="1.0.0",
)

# Load models once when the API starts
try:
    eta_model = joblib.load(ETA_MODEL_PATH)
    driver_model = joblib.load(DRIVER_MODEL_PATH)
except FileNotFoundError as exc:
    raise RuntimeError(
        f"Model file not found: {exc.filename}"
    ) from exc

ETA_FEATURES = [
    "start_point",
    "end_point",
    "direction",
    "segment",
    "hour",
    "day_of_week",
]

DRIVER_FEATURES = [
    "mean_acceleration",
    "acceleration_std",
    "harsh_braking_count",
    "sudden_acceleration_count",
    "speed_variation",
    "harsh_turn_count",
]


class ETAInput(BaseModel):
    start_point: int
    end_point: int
    direction: int
    segment: int
    hour: int = Field(ge=0, le=23)
    day_of_week: int = Field(ge=0, le=6)


class DriverInput(BaseModel):
    mean_acceleration: float
    acceleration_std: float = Field(ge=0)
    harsh_braking_count: int = Field(ge=0)
    sudden_acceleration_count: int = Field(ge=0)
    speed_variation: float = Field(ge=0)
    harsh_turn_count: int = Field(ge=0)


@app.get("/")
def home():
    return {
        "message": "Smart Bus Management AI API is running",
        "models_loaded": {
            "eta": True,
            "driver_behaviour": True,
        },
    }


@app.get("/health")
def health():
    return {"status": "ok"}


def read_atom_state():
    """Fetch the latest state from the AtomS3, ignoring any system proxy."""
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    with opener.open(f"{ATOM_URL}/api/state", timeout=2) as response:
        return json.load(response)


@app.get("/api/live")
def live():
    try:
        return {"connected": True, **read_atom_state()}
    except (OSError, ValueError, TypeError):
        return {"connected": False}


@app.post("/predict/eta")
def predict_eta(data: ETAInput):
    try:
        inputs = pd.DataFrame(
            [data.model_dump()],
            columns=ETA_FEATURES,
        )
        seconds = float(eta_model.predict(inputs)[0])

        return {
            "predicted_travel_time_seconds": round(seconds, 2),
            "predicted_travel_time_minutes": round(seconds / 60, 2),
            "unit": "seconds",
            "note": "Predicted segment travel time, not full-route ETA.",
        }
    except Exception as exc:
        raise HTTPException(
            status_code=500,
            detail=f"ETA prediction failed: {exc}",
        ) from exc


@app.post("/predict/driver")
def predict_driver(data: DriverInput):
    try:
        inputs = pd.DataFrame(
            [data.model_dump()],
            columns=DRIVER_FEATURES,
        )
        prediction = driver_model.predict(inputs)[0]

        result = {"predicted_driver_class": str(prediction)}

        if hasattr(driver_model, "predict_proba"):
            probabilities = driver_model.predict_proba(inputs)[0]
            result["class_probabilities"] = {
                str(label): round(float(probability), 4)
                for label, probability in zip(
                    driver_model.classes_, probabilities
                )
            }

        result["note"] = (
            "Prototype classification trained on synthetic data; "
            "not validated for real-world safety decisions."
        )
        return result

    except Exception as exc:
        raise HTTPException(
            status_code=500,
            detail=f"Driver prediction failed: {exc}",
        ) from exc




@app.get("/dashboard", include_in_schema=False)
def dashboard():
    return FileResponse(
        Path(__file__).resolve().parent / "dashboard.html"
    )