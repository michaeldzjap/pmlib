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

        this.assertException({ r1.at(\invalid) }, Error, "Non-numeric 1D location throws");
        this.assertException({ r2.at([0.1, 0.2, 0.3]) }, Error, "3-element 2D location throws");

        loc1 = r1.at(1.5);

        this.assertFloatEquals(loc1.location, 1.0, "1D location clips upper bound");

        loc2a = r2.at(0.25 @ 0.75);
        loc2b = r2.at([-0.5, 1.5]);

        this.assertEquals(loc2a.location, 0.25 @ 0.75, "2D Point location preserved");
        this.assertEquals(loc2b.location, 0.0 @ 1.0, "2D Array location converts to Point and clips");
    }

    test_networkDefBytecodeGeneration {
        var s1 = PMResonator1D(gamma: 220.0, kappa: 0.05, sigma0: 1.0, sigma1: 1e-5, mass: 0.01, maxModes: 32);
        var p1 = PMResonator2D(gamma: 140.0, kappa: 0.4, sigma0: 1.2, sigma1: 2e-5, mass: 0.05, eps: 1.5, maxModes: 64);
        var spr = PMSpring(k: 5000.0, gamma: 1.5, beta: 0.001);
        var def = PMNetworkDef.new;
        var expected;

        def.addConnection(s1.at(0.3), p1.at(0.4 @ 0.6), spr)
           .addConnection(p1.at(0.1 @ 0.1)) // default spring ground connection
           .addInput(s1.at(0.15), 0.8)
           .addOutput(p1.at(0.7 @ 0.8), 1.0);

        this.assertEquals(def.numConnections, 2, "Tracks connection count");
        this.assertEquals(def.numInputs, 1, "Tracks input count");
        this.assertEquals(def.numOutputs, 1, "Tracks output count");

        expected = [
            // Specs (registered lazily in order of first reference: s1 -> 0, p1 -> 1)
            1, 32, 220.0, 0.05, 1.0, 1e-5, 0.01,
            2, 64, 140.0, 0.4, 1.2, 2e-5, 0.05, 1.5,
            // Connections
            6, 0, 0.3, 1, 0.4, 0.6, 5000.0, 1.5, 0.001,
            4, 1, 0.1, 0.1, 1000.0, 1.1, 0.0,
            // IOs
            9, 0, 0.15, 0.8,
            12, 1, 0.7, 0.8, 1.0
        ];

        this.assertEquals(def.asBytecode, expected, "Generates exact bytecode sequence");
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
            SynthDef(\badRate, {
                PMNetwork.ar(def, [SinOsc.kr(10)]);
            });
        }, Error, "Control-rate audio input fails checkInputs");
    }

    test_serverImpulseResponse {
        var s1 = PMResonator1D(gamma: 250.0, kappa: 0.1, sigma0: 1.5, sigma1: 1e-5, mass: 0.01, maxModes: 24);
        var p1 = PMResonator2D(gamma: 160.0, kappa: 0.3, sigma0: 1.8, sigma1: 2e-5, mass: 0.04, eps: 1.3, maxModes: 32);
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
}
