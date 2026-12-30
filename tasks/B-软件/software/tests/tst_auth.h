#pragma once

#include <QObject>

// Generated explicitly into tst_auth_moc.cpp so this test also builds when
// the workspace path contains non-ASCII characters (passwords are not the
// only thing that should not pass through an ANSI command line).
class AuthTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void passwordHasherMatchesReferenceVectors();
    void migrationAddsLocalAccountsTable();
    void registrationIsFirstRunAndRoleSafe();
    void credentialsAreSaltedAndNotStoredInPlaintext();
    void loginRequiresCorrectPasswordRoleAndActiveAccount();
    void loginUiShowsRequiredFieldsButtonsAndFailureText();
    void firstUserCanRegisterAndEnterWorkspace();
    void firstAdministratorUsesUnifiedLogin();
    void workspaceLimitsSubjectsAndMeasurements();
    void profileMigrationBackfillsNicknameFromLoginId();
    void profileSettingsValidateAndPersistSecurely();
    void accountSettingsUiSavesProfileAndLogsOut();
    void linkedPersonalProfilesAndUserDeletionAreSafe();
    void mainWindowChoosesMemberAndAdminDirectoryModes();
};
