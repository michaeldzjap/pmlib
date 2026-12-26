(
UnitTest.reportPasses = true;

TestPMNetwork.run;

Routine({
    while { UnitTest.running } { 0.1.wait };

    0.2.wait;

    (UnitTest.failures.size > 0).if { 1.exit } { 0.exit };
}).play(AppClock);
)
