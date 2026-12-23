# Models

| File | Model | Data | Test result |
|---|---|---|---|
| `bus_segment_travel_time_model.joblib` | Random Forest regressor (one-hot stops, direction, segment) | Public Astana bus segment dataset, 23,455 train / 6,165 test rows, no shared trips | MAE 57.6 s, RMSE 201.8 s |
| `driver_behaviour_model.joblib` | Random Forest classifier, 4 classes | **Synthetic**, 3,200 train / 800 test | Accuracy 80.12% |

Details: `eta_model_metadata.json`, `driver_behaviour_metadata.json`.

## Limitations
- The driver labels were generated from the input features by a formula, so 80.12% shows how well the model recovers that formula. It is **not** real-world driver-assessment accuracy.
- The ETA model predicts one segment's travel time, not a full-route arrival time. RMSE well above MAE points to some large misses. It was not validated on this project's hardware.

Saved with scikit-learn 1.6.1; use that version to load them. Joblib files can run code when loaded, so only load ones you trust. Training scripts are not included.
