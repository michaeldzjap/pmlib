(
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
