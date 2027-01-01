TestPMNetwork : UnitTest {

    test_resonatorValidation {
        this.assertException({ PMResonator1D(gamma: -1.0) }, Error, "Negative gamma throws");
        this.assertException({ PMResonator1D(kappa: -0.1) }, Error, "Negative kappa throws");
        this.assertException({ PMResonator1D(sigma0: -1.0) }, Error, "Negative sigma0 throws");
        this.assertException({ PMResonator1D(sigma1: -1.0) }, Error, "Negative sigma1 throws");
        this.assertException({ PMResonator1D(mass: 0.0) }, Error, "Zero mass throws");
        this.assertException({ PMResonator1D(maxModes: 0) }, Error, "Zero maxModes throws");
        this.assertException({ PMResonator2D(eps: 0.0) }, Error, "Zero eps throws");
    }

    test_locatableValidationAndClipping {
        var r1 = PMResonator1D.new;
        var r2 = PMResonator2D.new;
        var loc1, loc2a, loc2b;

        this.assertException({ r1.at(\invalid) }, Error, "Invalid 1D location throws");
        this.assertException({ r2.at([0.1, 0.2, 0.3]) }, Error, "3-element 2D location throws");

        loc1 = r1.at(1.5);

        this.assertFloatEquals(loc1.location, 1.0, "1D location clips upper bound");

        loc2a = r2.at(0.25 @ 0.75);
        loc2b = r2.at([-0.5, 1.5]);

        this.assertEquals(loc2a.location, 0.25 @ 0.75, "2D Point location preserved");
        this.assertEquals(loc2b.location, 0.0 @ 1.0, "2D Array location converts to Point and clips");
    }

    test_networkDefBytecodeAndControls {
        var s1 = PMResonator1D(gamma: 220.0, kappa: 0.05, sigma0: 1.0, sigma1: 1e-5, mass: 1.0, maxModes: 32);
        var p1 = PMResonator2D(gamma: 140.0, kappa: 0.4, sigma0: 1.2, sigma1: 2e-5, mass: 5.0, eps: 1.5, maxModes: 64);
        var spr = PMSpring(k: 5000.0, gamma: 1.5, beta: 0.001);
        var def = PMNetworkDef.new;
        var synthDef, controlsByName, bytecode;

        def.addConnection(s1.at(0.3), p1.at(0.4 @ 0.6), spr)
           .addConnection(p1.at(0.1 @ 0.1)) // default spring ground connection
           .addInput(s1.at(0.15), 0.8)
           .addOutput(p1.at(0.7 @ 0.8), 1.0);

        this.assertEquals(def.numConnections, 2, "Tracks connection count");
        this.assertEquals(def.numInputs, 1, "Tracks input count");
        this.assertEquals(def.numOutputs, 1, "Tracks output count");

        synthDef = SynthDef(\testPMControls, {
            bytecode = def.asBytecode;
            Out.ar(0, PMNetwork.ar(def, [DC.ar(0)]));
        });

        this.assertEquals(bytecode.size, 40, "Generates exact bytecode length");
        this.assertEquals(bytecode[0..1], [1, 32], "Spec1D header matches");
        this.assertEquals(bytecode[6], 1.0, "Spec1D mass matches");
        this.assertEquals(bytecode[7..8], [2, 64], "Spec2D header matches");
        this.assertEquals(bytecode[13..14], [5.0, 1.5], "Spec2D mass and eps match");
        this.assertEquals(bytecode[15..20], [6, 0, 0.3, 1, 0.4, 0.6], "Connection 1D-2D header matches");
        this.assertEquals(bytecode[24..27], [4, 1, 0.1, 0.1], "Connection 2D ground header matches");
        this.assertEquals([bytecode[31..32], bytecode[34..36], bytecode[39]], [[9, 0], [0.8, 12, 1], 1.0], "IO ports match");

        controlsByName = IdentityDictionary.new;

        synthDef.allControlNames.do { |cn|
            controlsByName[cn.name] = cn;
        };

        this.assertEquals(controlsByName[\r0_gamma].rate, \scalar, "r0_gamma is scalar (ir)");
        this.assertFloatEquals(controlsByName[\r0_gamma].defaultValue, 220.0, "r0_gamma default value");
        this.assertFloatEquals(controlsByName[\r0_kappa].defaultValue, 0.05, "r0_kappa default value");
        this.assertFloatEquals(controlsByName[\r0_sigma0].defaultValue, 1.0, "r0_sigma0 default value");
        this.assertFloatEquals(controlsByName[\r0_sigma1].defaultValue, 1e-5, "r0_sigma1 default value");

        this.assertEquals(controlsByName[\r1_gamma].rate, \scalar, "r1_gamma is scalar (ir)");
        this.assertFloatEquals(controlsByName[\r1_gamma].defaultValue, 140.0, "r1_gamma default value");

        this.assertEquals(controlsByName[\c0_k].rate, \control, "c0_k is control rate (kr)");
        this.assertFloatEquals(controlsByName[\c0_k].defaultValue, 5000.0, "c0_k default value");
        this.assertFloatEquals(controlsByName[\c0_gamma].defaultValue, 1.5, "c0_gamma default value");
        this.assertFloatEquals(controlsByName[\c0_beta].defaultValue, 0.001, "c0_beta default value");

        this.assertEquals(controlsByName[\c1_k].rate, \control, "c1_k is control rate (kr)");
        this.assertFloatEquals(controlsByName[\c1_k].defaultValue, 50000.0, "c1_k default value");
        this.assertFloatEquals(controlsByName[\c1_gamma].defaultValue, 1.1, "c1_gamma default value");
        this.assertFloatEquals(controlsByName[\c1_beta].defaultValue, 0.0, "c1_beta default value");

        this.assertEquals(controlsByName[\in0_x].rate, \control, "in0_x is control rate (kr)");
        this.assertFloatEquals(controlsByName[\in0_x].defaultValue, 0.15, "in0_x default value");

        this.assertEquals(controlsByName[\out0_x].rate, \control, "out0_x is control rate (kr)");
        this.assertFloatEquals(controlsByName[\out0_x].defaultValue, 0.7, "out0_x default value");
        this.assertEquals(controlsByName[\out0_y].rate, \control, "out0_y is control rate (kr)");
        this.assertFloatEquals(controlsByName[\out0_y].defaultValue, 0.8, "out0_y default value");
    }

    test_ugenGraphValidation {
        var s1 = PMResonator1D.new;
        var emptyDef = PMNetworkDef.new;
        var noConnDef = PMNetworkDef.new
            .addInput(s1.at(0.2))
            .addOutput(s1.at(0.8));
        var def = PMNetworkDef.new
            .addConnection(s1.at(0.5))
            .addInput(s1.at(0.2))
            .addOutput(s1.at(0.8));

        this.assertException({ PMNetwork.ar(\notADef) }, Error, "Non-PMNetworkDef throws");
        this.assertException({ PMNetwork.ar(emptyDef) }, Error, "Empty PMNetworkDef throws");
        this.assertException({ PMNetwork.ar(noConnDef) }, Error, "PMNetworkDef with no connections throws");
        this.assertException({ PMNetwork.ar(def, []) }, Error, "Mismatched input count throws");
        this.assertException({
            SynthDef(\badRateAudioIn, {
                PMNetwork.ar(def, [SinOsc.kr(10)]);
            });
        }, Error, "Control-rate audio input fails checkInputs");
        this.assertException({
            var badSpringDef = PMNetworkDef.new
                .addConnection(s1.at(0.5), PMSpring(k: SinOsc.ar(10)))
                .addInput(s1.at(0.2))
                .addOutput(s1.at(0.8));
            SynthDef(\badRateBytecode, {
                PMNetwork.ar(badSpringDef, [DC.ar(0)]);
            });
        }, Error, "Audio-rate spring parameter fails checkInputs");
    }

    test_serverImpulseResponse {
        var s1 = PMResonator1D(gamma: 250.0, kappa: 0.1, sigma0: 1.5, sigma1: 1e-5, mass: 1.0, maxModes: 24);
        var p1 = PMResonator2D(gamma: 160.0, kappa: 0.3, sigma0: 1.8, sigma1: 2e-5, mass: 4.0, eps: 1.3, maxModes: 32);
        var def = PMNetworkDef.new
            .addConnection(s1.at(0.35), p1.at(0.45 @ 0.55), PMSpring(k: 2e5, gamma: 1.8, beta: 0.0))
            .addInput(s1.at(0.15), 1.0)
            .addOutput(p1.at(0.75 @ 0.25), 1.0)
            .addOutput(s1.at(0.82), 1.0);
        var buf, synth, peak = 0.0;

        this.bootServer;

        buf = Buffer.alloc(Server.default, 2048, 2);

        Server.default.sync;

        synth = {
            var exc = Impulse.ar(0);
            var sig = PMNetwork.ar(def, [exc], oversample: 2);

            RecordBuf.ar(sig, buf, loop: 0, doneAction: Done.freeSelf);
            Silent.ar(2);
        }.play;

        0.15.wait;

        buf.loadToFloatArray(action: { |data|
            this.assert(data.every({ |x| x.isNaN.not and: { x.abs < inf } }), "All output samples are finite (no NaN/Inf)");

            peak = data.abs.maxItem;

            this.assert(peak > 1e-5, "Nonlinear coupled network produces non-silent audio (peak: %)".format(peak));
            this.assert(peak < 100.0, "Output amplitude stays bounded (peak: %)".format(peak));
        });

        0.1.wait;

        buf.free;
    }

    test_realtimeSpringAndInstanceResonatorParams {
        var s0 = PMResonator1D(gamma: 220.0, kappa: 0.1, sigma0: 1.0, sigma1: 1e-5, mass: 0.01, maxModes: 24);
        var s1 = PMResonator1D(gamma: 330.0, kappa: 0.1, sigma0: 1.0, sigma1: 1e-5, mass: 0.01, maxModes: 24);
        var def = PMNetworkDef.new
            .addConnection(s0.at(0.4), s1.at(0.4), PMSpring(k: 0.0, gamma: 1.5, beta: 0.0))
            .addInput(s0.at(0.2), 1.0)
            .addOutput(s1.at(0.7), 1.0);
        var buf, synth, peakBefore = 0.0, peakAfter = 0.0;

        this.bootServer;

        SynthDef(\testPMRealtime, { |out = 0, trig = 0|
            var exc = Trig1.ar(trig, SampleDur.ir) * 10.0;
            var sig = PMNetwork.ar(def, [exc], oversample: 1);
            Out.ar(out, sig);
        }).add;

        buf = Buffer.alloc(Server.default, 2048, 1);

        Server.default.sync;

        // Instantiate with custom resonator pitch (\r1_gamma) and initially decoupled spring (\c0_k = 0)
        synth = Synth(\testPMRealtime, [\r1_gamma, 440.0, \c0_k, 0.0, \trig, 1]);

        {
            RecordBuf.ar(In.ar(0, 1), buf, loop: 0, doneAction: Done.freeSelf);
            Silent.ar(1);
        }.play(addAction: \addToTail);

        0.1.wait;

        buf.loadToFloatArray(action: { |data|
            peakBefore = data.abs.maxItem;
            this.assertFloatEquals(peakBefore, 0.0, "Decoupled spring (c0_k = 0) produces silence on s1");
        });

        0.05.wait;

        // Enable coupling in real time via .set and re-trigger
        synth.set(\c0_k, 60000.0, \c0_gamma, 1.3, \trig, 0);

        0.02.wait;

        synth.set(\trig, 1);

        {
            RecordBuf.ar(In.ar(0, 1), buf, loop: 0, doneAction: Done.freeSelf);
            Silent.ar(1);
        }.play(addAction: \addToTail);

        0.1.wait;

        buf.loadToFloatArray(action: { |data|
            peakAfter = data.abs.maxItem;
            this.assert(peakAfter > 1e-5, "Updating c0_k in real time couples energy to s1 (peak: %)".format(peakAfter));
        });

        0.05.wait;

        synth.free;
        buf.free;
    }

    test_realtimePortLocationSweep {
        var s0 = PMResonator1D(gamma: 220.0, kappa: 0.05, sigma0: 0.5, sigma1: 1e-5, maxModes: 24);
        var def = PMNetworkDef.new
            .addConnection(s0.at(0.5), PMSpring(k: 0.0))
            .addInput(s0.at(0.2))
            .addOutput(s0.at(0.5));
        var buf, synth, peakCenter = 0.0, peakMoved = 0.0;

        this.bootServer;

        SynthDef(\testPMPortSweep, { |out = 0, trig = 0|
            var exc = Trig1.ar(trig, SampleDur.ir);
            var sig = PMNetwork.ar(def, [exc], oversample: 1);
            Out.ar(out, sig);
        }).add;

        buf = Buffer.alloc(Server.default, 2048, 1);

        Server.default.sync;

        // Excite at 0.2 and read at 0.5 (even harmonics cancelled at midpoint)
        synth = Synth(\testPMPortSweep, [\in0_x, 0.2, \out0_x, 0.5, \trig, 1]);

        {
            RecordBuf.ar(In.ar(0, 1), buf, loop: 0, doneAction: Done.freeSelf);
            Silent.ar(1);
        }.play(addAction: \addToTail);

        0.1.wait;

        buf.loadToFloatArray(action: { |data|
            peakCenter = data.abs.maxItem;
            this.assert(peakCenter > 1e-5, "Midpoint pickup produces non-silent audio (peak: %)".format(peakCenter));
        });

        0.05.wait;

        // Sweep input to 0.35 and output pickup to 0.15 in real time
        synth.set(\in0_x, 0.35, \out0_x, 0.15, \trig, 0);

        0.02.wait;

        synth.set(\trig, 1);

        {
            RecordBuf.ar(In.ar(0, 1), buf, loop: 0, doneAction: Done.freeSelf);
            Silent.ar(1);
        }.play(addAction: \addToTail);

        0.1.wait;

        buf.loadToFloatArray(action: { |data|
            peakMoved = data.abs.maxItem;
            this.assert(data.every({ |x| x.isNaN.not and: { x.abs < inf } }), "Swept port output remains finite");
            this.assert((peakMoved - peakCenter).abs > 1e-4, "Moving port locations changes spatial response");
        });

        0.05.wait;

        synth.free;
        buf.free;
    }
}
