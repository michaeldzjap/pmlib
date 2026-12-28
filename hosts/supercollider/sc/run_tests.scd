(
Routine({
    30.wait;

    "ERROR: TestPMNetwork timed out after 30s.".postln;

    1.exit;
}).play(SystemClock);

Routine({
    UnitTest.reset;
    UnitTest.reportPasses = true;

    TestPMNetwork.findTestMethods.do { |method|
        TestPMNetwork.new.runTestMethod(method, false);
    };

    UnitTest.report;

    (UnitTest.failures.size > 0).if { 1.exit } { 0.exit };
}).play(AppClock);
)
