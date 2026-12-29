-- 新增实板会话扩展信息，保留旧记录和原始采样。
CREATE TABLE board_measurements(
    session_id INTEGER PRIMARY KEY REFERENCES sessions(id),
    calibration_id INTEGER NOT NULL UNIQUE REFERENCES calibration_records(id),
    port TEXT NOT NULL, active_ms INTEGER
);
-- @@statement
CREATE TABLE board_events(
    id INTEGER PRIMARY KEY, session_id INTEGER NOT NULL REFERENCES sessions(id),
    stamp INTEGER NOT NULL, category TEXT NOT NULL, detail TEXT NOT NULL,
    confirmed_at INTEGER, confirmed_by TEXT
);
-- @@statement
CREATE INDEX idx_board_events_time ON board_events(stamp,session_id);
-- @@statement
CREATE TABLE subject_notes(
    subject_id INTEGER PRIMARY KEY REFERENCES subjects(id),
    age INTEGER CHECK(age BETWEEN 1 AND 130), gender TEXT, note TEXT
);
