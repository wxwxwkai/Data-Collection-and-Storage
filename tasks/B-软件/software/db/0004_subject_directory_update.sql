-- v4: let an administrator correct a teaching alias without rewriting the
-- append-only facts that reference the subject. Identity and creation time
-- remain immutable; updated_at_utc_ms records when the correction was saved.
DROP TRIGGER IF EXISTS trg_subjects_update_guard;
-- @@statement
CREATE TRIGGER trg_subjects_update_guard
BEFORE UPDATE ON subjects
WHEN NEW.id IS NOT OLD.id
  OR NEW.created_at_utc_ms IS NOT OLD.created_at_utc_ms
BEGIN
    SELECT RAISE(ABORT, 'subjects: only alias, is_active and updated_at_utc_ms may change');
END;
