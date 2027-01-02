# The test cases that skip themselves on the GitHub-hosted runners, as
# "<suite>: <reason>" exactly as the harness prints them
# ("<suite> skipped: <reason>"). Invoke-TestSuites fails a CI run in which a
# case skips that is not named here, so a test cannot stop running unnoticed
# (audit #669 TD-127). A case named here that runs after all is reported in
# the job summary and fails nothing: take its line out then.
#
# Why each one skips on the runners:
#   - the jobs run elevated, and three checks are about an unelevated token;
#   - the runners have four logical processors;
#   - the external BRIR captures are not in the repository;
#   - code page 949 and ICU depend on the Windows image.
@{
    Expected = @(
        'AsioTests: DriverNameText requires code page 949'
        'DeviceRecordTests: SameAsciiName requires ICU for matching transliterations'
        'EditorLogicTests: the process is elevated; the unelevated prepare assertions were skipped'
        'EditorLogicTests: the process is elevated; the owned-folder grant assertions were skipped'
        'EditorLogicTests: the process is elevated; the owned-file grant assertions were skipped'
        'EngineOrchestrationTests: set EAPO_XT_BRIR_DIR to a folder containing the external BRIR captures'
        'EngineOrchestrationTests: the machine has no more than eight logical processors'
    )
    # The memcheck job builds with AddressSanitizer, under which the tests that
    # fault on purpose and the allocation-failure tests exclude themselves.
    # Every such reason names AddressSanitizer.
    AllowedPatterns = @(
        'AddressSanitizer'
    )
}
