-- PulseLab · local teaching storage schema, version 1.
-- Every line below is one complete SQLite statement. The migration loader
-- splits on the marker and executes all parts of a file in one transaction.
-- Times ending in _utc_ms are Unix epoch milliseconds, never local wall time.

-- @@statement
CREATE TABLE subjects (
    id INTEGER PRIMARY KEY,
    alias TEXT NOT NULL COLLATE NOCASE UNIQUE
        CHECK(alias = trim(alias) AND length(alias) BETWEEN 1 AND 32),
    is_active INTEGER NOT NULL DEFAULT 1 CHECK(is_active IN (0, 1)),
    created_at_utc_ms INTEGER NOT NULL CHECK(created_at_utc_ms >= 0),
    updated_at_utc_ms INTEGER NOT NULL CHECK(updated_at_utc_ms >= created_at_utc_ms)
) STRICT;

-- @@statement
CREATE TABLE devices (
    id INTEGER PRIMARY KEY,
    device_code TEXT NOT NULL UNIQUE
        CHECK(device_code = trim(device_code) AND length(device_code) BETWEEN 4 AND 64),
    display_name TEXT NOT NULL
        CHECK(display_name = trim(display_name) AND length(display_name) BETWEEN 1 AND 64),
    origin TEXT NOT NULL CHECK(origin IN ('SIMULATED', 'REAL')),
    is_active INTEGER NOT NULL DEFAULT 1 CHECK(is_active IN (0, 1)),
    created_at_utc_ms INTEGER NOT NULL CHECK(created_at_utc_ms >= 0),
    updated_at_utc_ms INTEGER NOT NULL CHECK(updated_at_utc_ms >= created_at_utc_ms),
    CHECK((origin = 'SIMULATED' AND substr(device_code, 1, 4) = 'SIM-' AND length(device_code) > 4)
       OR (origin = 'REAL' AND substr(device_code, 1, 4) <> 'SIM-'))
) STRICT;

-- @@statement
CREATE TABLE config_snapshots (
    id INTEGER PRIMARY KEY,
    version_no INTEGER NOT NULL UNIQUE CHECK(version_no >= 1),
    created_at_utc_ms INTEGER NOT NULL CHECK(created_at_utc_ms >= 0),
    sampling_rate_hz INTEGER NOT NULL CHECK(sampling_rate_hz > 0),
    filter_method TEXT NOT NULL CHECK(length(trim(filter_method)) > 0),
    filter_params_json TEXT NOT NULL
        CHECK(CASE WHEN json_valid(filter_params_json)
                   THEN json_type(filter_params_json) = 'object' ELSE 0 END),
    hr_window_ms INTEGER NOT NULL CHECK(hr_window_ms > 0),
    hr_params_json TEXT NOT NULL
        CHECK(CASE WHEN json_valid(hr_params_json)
                   THEN json_type(hr_params_json) = 'object' ELSE 0 END),
    note TEXT
) STRICT;

-- @@statement
CREATE TABLE alert_rules (
    id INTEGER PRIMARY KEY,
    version_no INTEGER NOT NULL UNIQUE CHECK(version_no >= 1),
    created_at_utc_ms INTEGER NOT NULL CHECK(created_at_utc_ms >= 0),
    lower_bpm REAL NOT NULL CHECK(lower_bpm > 0),
    upper_bpm REAL NOT NULL CHECK(upper_bpm > lower_bpm),
    min_duration_ms INTEGER NOT NULL CHECK(min_duration_ms >= 0),
    cooldown_ms INTEGER NOT NULL CHECK(cooldown_ms >= 0),
    enabled INTEGER NOT NULL CHECK(enabled IN (0, 1)),
    note TEXT
) STRICT;

-- @@statement
CREATE TABLE sessions (
    id INTEGER PRIMARY KEY,
    subject_id INTEGER NOT NULL REFERENCES subjects(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    device_id INTEGER NOT NULL REFERENCES devices(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    origin TEXT NOT NULL CHECK(origin IN ('SIMULATED', 'REAL')),
    input_mode TEXT NOT NULL CHECK(input_mode IN ('LIVE', 'REPLAY')),
    config_snapshot_id INTEGER NOT NULL
        REFERENCES config_snapshots(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    algorithm_version TEXT NOT NULL CHECK(length(trim(algorithm_version)) > 0),
    app_version TEXT NOT NULL CHECK(length(trim(app_version)) > 0),
    protocol_version TEXT,
    firmware_version TEXT,
    source_ref TEXT,
    started_at_utc_ms INTEGER NOT NULL CHECK(started_at_utc_ms >= 0),
    ended_at_utc_ms INTEGER,
    status TEXT NOT NULL CHECK(status IN ('RUNNING', 'COMPLETED', 'ABORTED', 'INTERRUPTED')),
    CHECK(ended_at_utc_ms IS NULL OR ended_at_utc_ms >= started_at_utc_ms),
    CHECK(status <> 'RUNNING' OR ended_at_utc_ms IS NULL),
    CHECK(status NOT IN ('COMPLETED', 'ABORTED') OR ended_at_utc_ms IS NOT NULL)
) STRICT;

-- @@statement
CREATE INDEX idx_sessions_subject_time
    ON sessions(subject_id, started_at_utc_ms DESC);

-- @@statement
CREATE INDEX idx_sessions_device_time
    ON sessions(device_id, started_at_utc_ms DESC);

-- @@statement
CREATE INDEX idx_sessions_origin_time
    ON sessions(origin, started_at_utc_ms DESC);

-- @@statement
CREATE INDEX idx_sessions_status
    ON sessions(status);

-- @@statement
CREATE TABLE raw_samples (
    id INTEGER PRIMARY KEY,
    session_id INTEGER NOT NULL REFERENCES sessions(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    source_seq INTEGER CHECK(source_seq IS NULL OR source_seq >= 0),
    sampled_at_utc_ms INTEGER CHECK(sampled_at_utc_ms IS NULL OR sampled_at_utc_ms >= 0),
    device_time_raw INTEGER,
    received_at_utc_ms INTEGER NOT NULL CHECK(received_at_utc_ms >= 0),
    raw_adc INTEGER NOT NULL CHECK(typeof(raw_adc) = 'integer'),
    device_status_raw TEXT,
    UNIQUE(session_id, source_seq)
) STRICT;

-- @@statement
CREATE INDEX idx_raw_samples_session_received
    ON raw_samples(session_id, received_at_utc_ms, id);

-- @@statement
CREATE INDEX idx_raw_samples_session_sampled
    ON raw_samples(session_id, sampled_at_utc_ms, id);

-- @@statement
CREATE TABLE acquisition_gaps (
    id INTEGER PRIMARY KEY,
    session_id INTEGER NOT NULL REFERENCES sessions(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    after_sample_id INTEGER REFERENCES raw_samples(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    missing_from_seq INTEGER CHECK(missing_from_seq IS NULL OR missing_from_seq >= 0),
    missing_to_seq INTEGER CHECK(missing_to_seq IS NULL OR missing_to_seq >= 0),
    started_at_utc_ms INTEGER NOT NULL CHECK(started_at_utc_ms >= 0),
    ended_at_utc_ms INTEGER,
    kind TEXT NOT NULL CHECK(kind IN ('SEQ_GAP', 'TIME_GAP', 'DISCONNECT', 'REPLAY_MISSING', 'PROCESSING_GAP', 'OTHER')),
    detail TEXT,
    CHECK(ended_at_utc_ms IS NULL OR ended_at_utc_ms >= started_at_utc_ms),
    CHECK(missing_from_seq IS NULL OR missing_to_seq IS NULL OR missing_to_seq >= missing_from_seq)
) STRICT;

-- @@statement
CREATE INDEX idx_gaps_session_started
    ON acquisition_gaps(session_id, started_at_utc_ms, id);

-- @@statement
CREATE TABLE processed_samples (
    id INTEGER PRIMARY KEY,
    raw_sample_id INTEGER NOT NULL UNIQUE
        REFERENCES raw_samples(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    session_id INTEGER NOT NULL REFERENCES sessions(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    filtered_value REAL NOT NULL CHECK(typeof(filtered_value) IN ('real', 'integer')),
    config_snapshot_id INTEGER NOT NULL
        REFERENCES config_snapshots(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    algorithm_version TEXT NOT NULL CHECK(length(trim(algorithm_version)) > 0),
    computed_at_utc_ms INTEGER NOT NULL CHECK(computed_at_utc_ms >= 0)
) STRICT;

-- @@statement
CREATE INDEX idx_processed_samples_session_computed
    ON processed_samples(session_id, computed_at_utc_ms, id);

-- @@statement
CREATE TABLE processed_results (
    id INTEGER PRIMARY KEY,
    session_id INTEGER NOT NULL REFERENCES sessions(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    window_start_sample_id INTEGER NOT NULL
        REFERENCES raw_samples(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    window_end_sample_id INTEGER NOT NULL
        REFERENCES raw_samples(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    result_status TEXT NOT NULL CHECK(result_status IN ('OK', 'INVALID')),
    heart_rate_bpm REAL CHECK(heart_rate_bpm IS NULL OR heart_rate_bpm > 0),
    quality_score REAL CHECK(quality_score IS NULL OR quality_score BETWEEN 0 AND 100),
    quality_grade TEXT NOT NULL CHECK(quality_grade IN ('GOOD', 'FAIR', 'POOR', 'INVALID')),
    quality_reason TEXT,
    result_reason TEXT,
    config_snapshot_id INTEGER NOT NULL
        REFERENCES config_snapshots(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    algorithm_version TEXT NOT NULL CHECK(length(trim(algorithm_version)) > 0),
    computed_at_utc_ms INTEGER NOT NULL CHECK(computed_at_utc_ms >= 0),
    CHECK(window_end_sample_id >= window_start_sample_id),
    CHECK((result_status = 'OK' AND heart_rate_bpm IS NOT NULL
           AND quality_grade IN ('GOOD', 'FAIR', 'POOR'))
       OR (result_status = 'INVALID' AND heart_rate_bpm IS NULL
           AND quality_grade = 'INVALID')),
    UNIQUE(session_id, window_start_sample_id, window_end_sample_id,
           config_snapshot_id, algorithm_version)
) STRICT;

-- @@statement
CREATE INDEX idx_processed_results_session_computed
    ON processed_results(session_id, computed_at_utc_ms, id);

-- @@statement
CREATE INDEX idx_processed_results_session_end
    ON processed_results(session_id, window_end_sample_id, id);

-- @@statement
CREATE TABLE alerts (
    id INTEGER PRIMARY KEY,
    session_id INTEGER NOT NULL REFERENCES sessions(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    result_id INTEGER NOT NULL REFERENCES processed_results(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    rule_id INTEGER NOT NULL REFERENCES alert_rules(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    rule_version INTEGER NOT NULL CHECK(rule_version >= 1),
    alert_kind TEXT NOT NULL CHECK(alert_kind IN ('LOW_BPM', 'HIGH_BPM')),
    threshold_bpm REAL NOT NULL CHECK(threshold_bpm > 0),
    measured_bpm REAL NOT NULL CHECK(measured_bpm > 0),
    quality_grade TEXT NOT NULL CHECK(quality_grade IN ('GOOD', 'FAIR', 'POOR')),
    triggered_at_utc_ms INTEGER NOT NULL CHECK(triggered_at_utc_ms >= 0),
    UNIQUE(result_id, rule_id, alert_kind)
) STRICT;

-- @@statement
CREATE INDEX idx_alerts_session_triggered
    ON alerts(session_id, triggered_at_utc_ms, id);

-- @@statement
CREATE INDEX idx_alerts_triggered
    ON alerts(triggered_at_utc_ms, id);

-- @@statement
CREATE INDEX idx_alerts_result
    ON alerts(result_id);

-- @@statement
CREATE INDEX idx_alerts_rule
    ON alerts(rule_id, rule_version);

-- @@statement
CREATE TABLE alert_acks (
    id INTEGER PRIMARY KEY,
    alert_id INTEGER NOT NULL UNIQUE REFERENCES alerts(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    acknowledged_by TEXT NOT NULL
        CHECK(acknowledged_by = trim(acknowledged_by) AND length(acknowledged_by) BETWEEN 1 AND 64),
    acknowledged_at_utc_ms INTEGER NOT NULL CHECK(acknowledged_at_utc_ms >= 0),
    note TEXT
) STRICT;

-- @@statement
CREATE TABLE calibration_records (
    id INTEGER PRIMARY KEY,
    device_id INTEGER NOT NULL REFERENCES devices(id) ON UPDATE RESTRICT ON DELETE RESTRICT,
    operator_label TEXT NOT NULL CHECK(length(trim(operator_label)) > 0),
    started_at_utc_ms INTEGER NOT NULL CHECK(started_at_utc_ms >= 0),
    finished_at_utc_ms INTEGER,
    outcome_code TEXT,
    protocol_version TEXT,
    firmware_version TEXT,
    parameters_json TEXT NOT NULL DEFAULT '{}'
        CHECK(CASE WHEN json_valid(parameters_json)
                   THEN json_type(parameters_json) = 'object' ELSE 0 END),
    note TEXT,
    CHECK(finished_at_utc_ms IS NULL OR finished_at_utc_ms >= started_at_utc_ms)
) STRICT;

-- @@statement
CREATE INDEX idx_calibration_records_device_started
    ON calibration_records(device_id, started_at_utc_ms, id);

-- @@statement
CREATE TABLE export_records (
    id INTEGER PRIMARY KEY,
    created_at_utc_ms INTEGER NOT NULL CHECK(created_at_utc_ms >= 0),
    format TEXT NOT NULL CHECK(format IN ('PDF', 'CSV')),
    status TEXT NOT NULL CHECK(status IN ('SUCCESS', 'FAILED')),
    time_basis TEXT NOT NULL CHECK(time_basis IN ('RECEIVED', 'SAMPLED')),
    time_start_utc_ms INTEGER NOT NULL CHECK(time_start_utc_ms >= 0),
    time_end_utc_ms INTEGER NOT NULL CHECK(time_end_utc_ms > time_start_utc_ms),
    origin_filter TEXT CHECK(origin_filter IS NULL OR origin_filter IN ('SIMULATED', 'REAL')),
    filters_json TEXT NOT NULL DEFAULT '{}'
        CHECK(CASE WHEN json_valid(filters_json)
                   THEN json_type(filters_json) = 'object' ELSE 0 END),
    display_timezone_id TEXT NOT NULL CHECK(length(trim(display_timezone_id)) > 0),
    output_display_name TEXT,
    failure_reason TEXT
) STRICT;

-- @@statement
CREATE INDEX idx_export_records_created
    ON export_records(created_at_utc_ms DESC, id DESC);

-- @@statement
CREATE TRIGGER trg_subjects_update_guard
BEFORE UPDATE ON subjects
WHEN NEW.id IS NOT OLD.id
  OR NEW.alias IS NOT OLD.alias
  OR NEW.created_at_utc_ms IS NOT OLD.created_at_utc_ms
BEGIN
    SELECT RAISE(ABORT, 'subjects: only is_active and updated_at_utc_ms may change');
END;

-- @@statement
CREATE TRIGGER trg_subjects_no_delete
BEFORE DELETE ON subjects
BEGIN
    SELECT RAISE(ABORT, 'subjects are never deleted; deactivate instead');
END;

-- @@statement
CREATE TRIGGER trg_devices_update_guard
BEFORE UPDATE ON devices
WHEN NEW.id IS NOT OLD.id
  OR NEW.device_code IS NOT OLD.device_code
  OR NEW.origin IS NOT OLD.origin
  OR NEW.created_at_utc_ms IS NOT OLD.created_at_utc_ms
BEGIN
    SELECT RAISE(ABORT, 'devices: code, origin and creation time are immutable');
END;

-- @@statement
CREATE TRIGGER trg_devices_no_delete
BEFORE DELETE ON devices
BEGIN
    SELECT RAISE(ABORT, 'devices are never deleted; deactivate instead');
END;

-- @@statement
CREATE TRIGGER trg_config_snapshots_no_update
BEFORE UPDATE ON config_snapshots
BEGIN
    SELECT RAISE(ABORT, 'config_snapshots are immutable; append a new version');
END;

-- @@statement
CREATE TRIGGER trg_config_snapshots_no_delete
BEFORE DELETE ON config_snapshots
BEGIN
    SELECT RAISE(ABORT, 'config_snapshots are append-only');
END;

-- @@statement
CREATE TRIGGER trg_alert_rules_no_update
BEFORE UPDATE ON alert_rules
BEGIN
    SELECT RAISE(ABORT, 'alert_rules are immutable; append a new version');
END;

-- @@statement
CREATE TRIGGER trg_alert_rules_no_delete
BEFORE DELETE ON alert_rules
BEGIN
    SELECT RAISE(ABORT, 'alert_rules are append-only');
END;

-- @@statement
CREATE TRIGGER trg_sessions_origin_matches_device
BEFORE INSERT ON sessions
WHEN EXISTS (
    SELECT 1 FROM devices
    WHERE id = NEW.device_id AND origin <> NEW.origin
)
BEGIN
    SELECT RAISE(ABORT, 'sessions.origin must equal the selected device origin');
END;

-- @@statement
CREATE TRIGGER trg_sessions_initial_running
BEFORE INSERT ON sessions
WHEN NEW.status <> 'RUNNING'
BEGIN
    SELECT RAISE(ABORT, 'sessions must begin as RUNNING');
END;

-- @@statement
CREATE TRIGGER trg_sessions_finalize_once
BEFORE UPDATE ON sessions
WHEN NEW.id IS NOT OLD.id
  OR NEW.subject_id IS NOT OLD.subject_id
  OR NEW.device_id IS NOT OLD.device_id
  OR NEW.origin IS NOT OLD.origin
  OR NEW.input_mode IS NOT OLD.input_mode
  OR NEW.config_snapshot_id IS NOT OLD.config_snapshot_id
  OR NEW.algorithm_version IS NOT OLD.algorithm_version
  OR NEW.app_version IS NOT OLD.app_version
  OR NEW.protocol_version IS NOT OLD.protocol_version
  OR NEW.firmware_version IS NOT OLD.firmware_version
  OR NEW.source_ref IS NOT OLD.source_ref
  OR NEW.started_at_utc_ms IS NOT OLD.started_at_utc_ms
  OR OLD.status <> 'RUNNING'
  OR NEW.status NOT IN ('COMPLETED', 'ABORTED', 'INTERRUPTED')
BEGIN
    SELECT RAISE(ABORT, 'sessions: only one RUNNING to terminal transition is allowed');
END;

-- @@statement
CREATE TRIGGER trg_sessions_no_delete
BEFORE DELETE ON sessions
BEGIN
    SELECT RAISE(ABORT, 'sessions are never deleted');
END;

-- @@statement
CREATE TRIGGER trg_raw_samples_require_running
BEFORE INSERT ON raw_samples
WHEN NOT EXISTS (
    SELECT 1 FROM sessions WHERE id = NEW.session_id AND status = 'RUNNING'
)
BEGIN
    SELECT RAISE(ABORT, 'raw_samples require a RUNNING session');
END;

-- @@statement
CREATE TRIGGER trg_raw_samples_simulated_sequence
BEFORE INSERT ON raw_samples
WHEN NEW.source_seq IS NULL
 AND EXISTS (
     SELECT 1 FROM sessions WHERE id = NEW.session_id AND origin = 'SIMULATED'
 )
BEGIN
    SELECT RAISE(ABORT, 'SIMULATED raw_samples require source_seq');
END;

-- @@statement
CREATE TRIGGER trg_raw_samples_no_update
BEFORE UPDATE ON raw_samples
BEGIN
    SELECT RAISE(ABORT, 'raw_samples are append-only facts');
END;

-- @@statement
CREATE TRIGGER trg_raw_samples_no_delete
BEFORE DELETE ON raw_samples
BEGIN
    SELECT RAISE(ABORT, 'raw_samples are append-only facts');
END;

-- @@statement
CREATE TRIGGER trg_gaps_update_guard
BEFORE UPDATE ON acquisition_gaps
WHEN OLD.ended_at_utc_ms IS NOT NULL
  OR NEW.ended_at_utc_ms IS NULL
  OR NEW.id IS NOT OLD.id
  OR NEW.session_id IS NOT OLD.session_id
  OR NEW.after_sample_id IS NOT OLD.after_sample_id
  OR NEW.missing_from_seq IS NOT OLD.missing_from_seq
  OR NEW.missing_to_seq IS NOT OLD.missing_to_seq
  OR NEW.started_at_utc_ms IS NOT OLD.started_at_utc_ms
  OR NEW.kind IS NOT OLD.kind
  OR NEW.detail IS NOT OLD.detail
BEGIN
    SELECT RAISE(ABORT, 'acquisition_gaps: only an open gap may have ended_at set once');
END;

-- @@statement
CREATE TRIGGER trg_gaps_no_delete
BEFORE DELETE ON acquisition_gaps
BEGIN
    SELECT RAISE(ABORT, 'acquisition_gaps are append-only facts');
END;

-- @@statement
CREATE TRIGGER trg_processed_samples_lineage
BEFORE INSERT ON processed_samples
WHEN EXISTS (
    SELECT 1
    FROM raw_samples r
    JOIN sessions s ON s.id = r.session_id
    WHERE r.id = NEW.raw_sample_id
      AND (r.session_id <> NEW.session_id
           OR s.config_snapshot_id <> NEW.config_snapshot_id
           OR s.algorithm_version <> NEW.algorithm_version)
)
BEGIN
    SELECT RAISE(ABORT, 'processed_samples must match raw sample session, config and algorithm version');
END;

-- @@statement
CREATE TRIGGER trg_processed_samples_no_update
BEFORE UPDATE ON processed_samples
BEGIN
    SELECT RAISE(ABORT, 'processed_samples are immutable');
END;

-- @@statement
CREATE TRIGGER trg_processed_samples_no_delete
BEFORE DELETE ON processed_samples
BEGIN
    SELECT RAISE(ABORT, 'processed_samples are immutable');
END;

-- @@statement
CREATE TRIGGER trg_processed_results_lineage
BEFORE INSERT ON processed_results
WHEN EXISTS (
    SELECT 1
    FROM raw_samples rs
    JOIN raw_samples re ON re.id = NEW.window_end_sample_id
    JOIN sessions s ON s.id = NEW.session_id
    WHERE rs.id = NEW.window_start_sample_id
      AND (rs.session_id <> NEW.session_id
           OR re.session_id <> NEW.session_id
           OR s.config_snapshot_id <> NEW.config_snapshot_id
           OR s.algorithm_version <> NEW.algorithm_version)
)
BEGIN
    SELECT RAISE(ABORT, 'processed_results must use same-session raw endpoints and the session config and algorithm version');
END;

-- @@statement
CREATE TRIGGER trg_processed_results_no_update
BEFORE UPDATE ON processed_results
BEGIN
    SELECT RAISE(ABORT, 'processed_results are immutable');
END;

-- @@statement
CREATE TRIGGER trg_processed_results_no_delete
BEFORE DELETE ON processed_results
BEGIN
    SELECT RAISE(ABORT, 'processed_results are immutable');
END;

-- @@statement
CREATE TRIGGER trg_alerts_fact_matches_rule_and_result
BEFORE INSERT ON alerts
WHEN EXISTS (
    SELECT 1
    FROM processed_results r
    JOIN alert_rules q ON q.id = NEW.rule_id
    WHERE r.id = NEW.result_id
      AND (r.session_id <> NEW.session_id
           OR r.result_status <> 'OK'
           OR q.version_no <> NEW.rule_version
           OR r.heart_rate_bpm <> NEW.measured_bpm
           OR r.quality_grade <> NEW.quality_grade
           OR (NEW.alert_kind = 'LOW_BPM'
               AND (NEW.threshold_bpm <> q.lower_bpm OR NEW.measured_bpm > q.lower_bpm))
           OR (NEW.alert_kind = 'HIGH_BPM'
               AND (NEW.threshold_bpm <> q.upper_bpm OR NEW.measured_bpm < q.upper_bpm)))
)
BEGIN
    SELECT RAISE(ABORT, 'alerts must snapshot a valid result and the matching rule version threshold');
END;

-- @@statement
CREATE TRIGGER trg_alerts_no_update
BEFORE UPDATE ON alerts
BEGIN
    SELECT RAISE(ABORT, 'alerts are immutable facts');
END;

-- @@statement
CREATE TRIGGER trg_alerts_no_delete
BEFORE DELETE ON alerts
BEGIN
    SELECT RAISE(ABORT, 'alerts are immutable facts');
END;

-- @@statement
CREATE TRIGGER trg_alert_acks_time_order
BEFORE INSERT ON alert_acks
WHEN EXISTS (
    SELECT 1 FROM alerts
    WHERE id = NEW.alert_id AND NEW.acknowledged_at_utc_ms < triggered_at_utc_ms
)
BEGIN
    SELECT RAISE(ABORT, 'an acknowledgement cannot predate its alert');
END;

-- @@statement
CREATE TRIGGER trg_alert_acks_no_update
BEFORE UPDATE ON alert_acks
BEGIN
    SELECT RAISE(ABORT, 'alert_acks are append-only facts');
END;

-- @@statement
CREATE TRIGGER trg_alert_acks_no_delete
BEFORE DELETE ON alert_acks
BEGIN
    SELECT RAISE(ABORT, 'alert_acks are append-only facts');
END;

-- @@statement
CREATE TRIGGER trg_calibration_records_real_only
BEFORE INSERT ON calibration_records
WHEN EXISTS (
    SELECT 1 FROM devices WHERE id = NEW.device_id AND origin <> 'REAL'
)
BEGIN
    SELECT RAISE(ABORT, 'simulated devices cannot have calibration_records');
END;

-- @@statement
CREATE TRIGGER trg_calibration_records_device_immutable
BEFORE UPDATE ON calibration_records
WHEN NEW.id IS NOT OLD.id
  OR NEW.device_id IS NOT OLD.device_id
  OR NEW.operator_label IS NOT OLD.operator_label
  OR NEW.started_at_utc_ms IS NOT OLD.started_at_utc_ms
  OR NEW.protocol_version IS NOT OLD.protocol_version
  OR NEW.firmware_version IS NOT OLD.firmware_version
BEGIN
    SELECT RAISE(ABORT, 'calibration_records: device, operator, start and versions are immutable');
END;

-- @@statement
CREATE TRIGGER trg_export_records_no_update
BEFORE UPDATE ON export_records
BEGIN
    SELECT RAISE(ABORT, 'export_records are append-only audit facts');
END;

-- @@statement
CREATE TRIGGER trg_export_records_no_delete
BEFORE DELETE ON export_records
BEGIN
    SELECT RAISE(ABORT, 'export_records are append-only audit facts');
END;
