-- Reconstructed from the columns the Python scripts read and write.
create table if not exists bus_telemetry (
  id              bigint generated always as identity primary key,
  packet_id       text unique not null,
  bus_id          text not null,
  recorded_at     text,
  gps_valid       boolean,
  latitude        double precision,
  longitude       double precision,
  speed_kmph      double precision,
  passenger_count integer,
  accel_x         double precision,
  accel_y         double precision,
  accel_z         double precision,
  satellites      integer,
  raw_payload     jsonb,
  received_at     timestamptz not null default now()
);
alter table bus_telemetry enable row level security;
