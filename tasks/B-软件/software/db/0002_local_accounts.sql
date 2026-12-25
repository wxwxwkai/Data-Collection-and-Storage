-- PulseLab · local application accounts, schema version 2.
-- Accounts gate access to the desktop application. They are deliberately
-- separate from teaching subjects and devices, and contain no phone/email
-- identity data. Passwords are stored only as salted PBKDF2-HMAC-SHA256
-- results; the plaintext password must never be written to this database.

-- @@statement
CREATE TABLE app_users (
    id INTEGER PRIMARY KEY,
    login_id TEXT NOT NULL COLLATE NOCASE UNIQUE
        CHECK(login_id = trim(login_id)
              AND length(login_id) BETWEEN 3 AND 32
              AND login_id NOT GLOB '*[^A-Za-z0-9_.-]*'),
    role TEXT NOT NULL CHECK(role IN ('USER', 'ADMIN')),
    password_salt BLOB NOT NULL
        CHECK(typeof(password_salt) = 'blob' AND length(password_salt) = 16),
    password_hash BLOB NOT NULL
        CHECK(typeof(password_hash) = 'blob' AND length(password_hash) = 32),
    kdf_algorithm TEXT NOT NULL
        CHECK(kdf_algorithm = 'PBKDF2-HMAC-SHA256'),
    kdf_iterations INTEGER NOT NULL
        CHECK(kdf_iterations BETWEEN 100000 AND 10000000),
    is_active INTEGER NOT NULL DEFAULT 1 CHECK(is_active IN (0, 1)),
    created_at_utc_ms INTEGER NOT NULL CHECK(created_at_utc_ms >= 0),
    updated_at_utc_ms INTEGER NOT NULL CHECK(updated_at_utc_ms >= created_at_utc_ms),
    last_login_at_utc_ms INTEGER
        CHECK(last_login_at_utc_ms IS NULL OR last_login_at_utc_ms >= created_at_utc_ms)
) STRICT;
