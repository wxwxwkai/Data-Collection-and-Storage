-- 本机普通账号与个人受测者一一关联；账号注销只停用档案，保留历史外键。
ALTER TABLE app_users ADD COLUMN subject_id INTEGER
    REFERENCES subjects(id) ON DELETE SET NULL
    CHECK(subject_id IS NULL OR subject_id > 0);
-- @@statement
CREATE UNIQUE INDEX idx_app_users_subject_id ON app_users(subject_id)
    WHERE subject_id IS NOT NULL;
-- @@statement
ALTER TABLE subjects ADD COLUMN account_owned INTEGER NOT NULL DEFAULT 0
    CHECK(account_owned IN (0, 1));
-- @@statement
-- 仅用于旧版数据库升级：为已有普通账号建立对应档案。若历史手工档案恰好
-- 占用了默认名称，则顺延到第一个未占用的后缀，避免误绑定或升级失败。
CREATE TEMP TABLE _account_subject_backfill AS
    WITH RECURSIVE candidates(account_id, suffix, alias) AS (
        SELECT id, 0, printf('用户%06d', id)
        FROM app_users WHERE role = 'USER' AND subject_id IS NULL
        UNION ALL
        SELECT account_id, suffix + 1, printf('用户%06d', account_id) || '-' || (suffix + 1)
        FROM candidates c
        WHERE EXISTS(SELECT 1 FROM subjects s WHERE s.alias = c.alias)
    )
    SELECT c.account_id, c.alias
    FROM candidates c
    WHERE NOT EXISTS(SELECT 1 FROM subjects s WHERE s.alias = c.alias);
-- @@statement
INSERT INTO subjects(alias, is_active, created_at_utc_ms, updated_at_utc_ms, account_owned)
    SELECT b.alias, 1, a.created_at_utc_ms, a.updated_at_utc_ms, 1
    FROM _account_subject_backfill b JOIN app_users a ON a.id = b.account_id;
-- @@statement
UPDATE app_users
    SET subject_id = (
        SELECT s.id FROM subjects s
        JOIN _account_subject_backfill b ON b.alias = s.alias
        WHERE b.account_id = app_users.id
    )
    WHERE role = 'USER' AND subject_id IS NULL;
-- @@statement
DROP TABLE _account_subject_backfill;
-- @@statement
ALTER TABLE subject_notes ADD COLUMN height_cm REAL
    CHECK(height_cm IS NULL OR (height_cm >= 80.0 AND height_cm <= 250.0));
-- @@statement
ALTER TABLE subject_notes ADD COLUMN weight_kg REAL
    CHECK(weight_kg IS NULL OR (weight_kg >= 20.0 AND weight_kg <= 300.0));
