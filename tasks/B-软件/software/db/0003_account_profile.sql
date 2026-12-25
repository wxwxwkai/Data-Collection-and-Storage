-- PulseLab · local account profile settings, schema version 3.
-- Nicknames are display labels only. Phone numbers are optional local contact
-- information and are never used as a login credential or for SMS delivery.

-- @@statement
ALTER TABLE app_users ADD COLUMN nickname TEXT NOT NULL DEFAULT '本地用户'
    CHECK(nickname = trim(nickname) AND length(nickname) BETWEEN 1 AND 24);

-- @@statement
UPDATE app_users SET nickname = substr(login_id, 1, 24);

-- @@statement
ALTER TABLE app_users ADD COLUMN phone_number TEXT
    CHECK(phone_number IS NULL OR
          (typeof(phone_number) = 'text'
           AND length(phone_number) = 11
           AND phone_number NOT GLOB '*[^0-9]*'
           AND phone_number GLOB '1[3-9]*'));

-- @@statement
CREATE UNIQUE INDEX ux_app_users_phone_number ON app_users(phone_number)
    WHERE phone_number IS NOT NULL;
