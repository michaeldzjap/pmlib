PMDimensionable {
    dimension {
        ^this.subclassResponsibility(thisMethod);
    }
}

PMLocatable : PMDimensionable {
    var <spec, <location;

    *new { |spec|
        (this === PMLocatable).if {
            ^this.subclassResponsibility(thisMethod);
        }

        ^super.new.init(spec);
    }

    init { |spec|
        this.spec = spec;
    }

    spec_ { |value|
        value.isKindOf(PMResonator).not.if {
            Error("Spec must be an instance of PMResonator.").throw;
        };

        spec = value;
    }
}

PMLocatable1D : PMLocatable {
    *new { |spec, location|
        ^super.new(spec).initLocation(location);
    }

    initLocation { |location|
        this.location = location;
    }

    dimension {
        ^1;
    }

    location_ { |value|
        (value.isNumber.not and: { value.isUGen.not }).if {
            Error("Location must be a number or UGen between 0.0 and 1.0.").throw;
        };

        location = value.isNumber.if { value.clip(0.0, 1.0) } { value };
    }
}

PMLocatable2D : PMLocatable {
    *new { |spec, location|
        ^super.new(spec).initLocation(location);
    }

    initLocation { |location|
        this.location = location;
    }

    location_ { |value|
        var point = case
            { value.isKindOf(Point) } { value }
            { value.isArray and: { value.size == 2 } and: { value.every { |v| v.isNumber or: { v.isUGen } } } } { value.asPoint }
            { Error("Location must be a Point or a 2-element Array of numbers or UGens between 0.0 and 1.0.").throw };

        location = Point(
            point.x.isNumber.if { point.x.clip(0.0, 1.0) } { point.x },
            point.y.isNumber.if { point.y.clip(0.0, 1.0) } { point.y }
        );
    }

    dimension {
        ^2;
    }
}

PMResonator : PMDimensionable {
    var <gamma, <kappa, <sigma0, <sigma1, <mass, maxModes;

    *new { |gamma = 100.0, kappa = 0.1, sigma0 = 0.65, sigma1 = 0.005, mass = 1.0, maxModes = 150|
        (this === PMResonator).if {
            ^this.subclassResponsibility(thisMethod);
        }

        ^super.new.init(gamma, kappa, sigma0, sigma1, mass, maxModes);
    }

    init { |gamma, kappa, sigma0, sigma1, mass, maxModes|
        this.gamma = gamma;
        this.kappa = kappa;
        this.sigma0 = sigma0;
        this.sigma1 = sigma1;
        this.mass = mass;
        this.maxModes = maxModes;
    }

    gamma_ { |value|
        (value.isNumber and: { value < 0.0 }).if {
            Error("Gamma must be non-negative.").throw;
        };

        gamma = value;
    }

    kappa_ { |value|
        (value.isNumber and: { value < 0.0 }).if {
            Error("Kappa must be non-negative.").throw;
        };

        kappa = value;
    }

    sigma0_ { |value|
        (value.isNumber and: { value < 0.0 }).if {
            Error("Sigma0 must be non-negative.").throw;
        };

        sigma0 = value;
    }

    sigma1_ { |value|
        (value.isNumber and: { value < 0.0 }).if {
            Error("Sigma1 must be non-negative.").throw;
        };

        sigma1 = value;
    }

    mass_ { |value|
        (value.isNumber and: { value <= 0.0 }).if {
            Error("M must be strictly positive.").throw;
        };

        mass = value;
    }

    maxModes {
        ^maxModes.asInteger;
    }

    maxModes_ { |value|
        (value.isNumber and: { value <= 0 }).if {
            Error("Max modes must be strictly positive.").throw;
        };

        maxModes = value;
    }

    at { |location|
        ^this.subclassResponsibility(thisMethod);
    }

    asBytecode {
        ^this.subclassResponsibility(thisMethod);
    }

    prControlParams { |idx|
        var prefix = "r%_".format(idx);

        ^[
            (gamma.isNumber and: { UGen.buildSynthDef.notNil }).if { NamedControl.ir((prefix ++ "gamma").asSymbol, gamma) } { gamma },
            (kappa.isNumber and: { UGen.buildSynthDef.notNil }).if { NamedControl.ir((prefix ++ "kappa").asSymbol, kappa) } { kappa },
            (sigma0.isNumber and: { UGen.buildSynthDef.notNil }).if { NamedControl.ir((prefix ++ "sigma0").asSymbol, sigma0) } { sigma0 },
            (sigma1.isNumber and: { UGen.buildSynthDef.notNil }).if { NamedControl.ir((prefix ++ "sigma1").asSymbol, sigma1) } { sigma1 },
        ];
    }
}

PMResonator1D : PMResonator {
    dimension {
        ^1;
    }

    at { |location|
        ^PMLocatable1D(this, location);
    }

    asBytecode { |idx = 0|
        ^[1, this.maxModes] ++ this.prControlParams(idx) ++ [mass];
    }
}

PMResonator2D : PMResonator {
    var <eps;

    *new { |gamma = 100.0, kappa = 0.1, sigma0 = 0.65, sigma1 = 0.005, mass = 1.0, eps = 1.0, maxModes = 150|
        ^super.new(gamma, kappa, sigma0, sigma1, mass, maxModes).initEps(eps);
    }

    initEps { |eps|
        this.eps = eps;
    }

    eps_ { |value|
        (value.isNumber and: { value <= 0.0 }).if {
            Error("Aspect ratio epsilon must be strictly positive.").throw;
        };

        eps = value;
    }

    dimension {
        ^2;
    }

    at { |location|
        ^PMLocatable2D(this, location);
    }

    asBytecode { |idx = 0|
        ^[2, this.maxModes] ++ this.prControlParams(idx) ++ [mass, eps];
    }
}

PMSpring {
    var <k, <gamma, <beta;

    *new { |k = 50000.0, gamma = 1.1, beta = 0.0|
        ^super.new.init(k, gamma, beta);
    }

    init { |k, gamma, beta|
        this.k = k;
        this.gamma = gamma;
        this.beta = beta;
    }

    k_ { |value|
        (value.isNumber and: { value.inclusivelyBetween(0.0, 1e15).not }).if {
            Error("Stiffness coefficient K must be between 0 and 1e15.").throw;
        };

        k = value;
    }

    gamma_ { |value|
        (value.isNumber and: { value.inclusivelyBetween(1e-6, 100.0).not }).if {
            Error("Nonlinear exponent gamma must be between 1e-6 and 100.").throw;
        };

        gamma = value;
    }

    beta_ { |value|
        (value.isNumber and: { value.inclusivelyBetween(0, 1e6).not }).if {
            Error("Gap beta must be between 0 and 1e6.").throw;
        };

        beta = value;
    }

    asControlArray { |idx = 0|
        var prefix = "c%_".format(idx);

        ^[
            (k.isNumber and: { UGen.buildSynthDef.notNil }).if { NamedControl.kr((prefix ++ "k").asSymbol, k) } { k },
            (gamma.isNumber and: { UGen.buildSynthDef.notNil }).if { NamedControl.kr((prefix ++ "gamma").asSymbol, gamma) } { gamma },
            (beta.isNumber and: { UGen.buildSynthDef.notNil }).if { NamedControl.kr((prefix ++ "beta").asSymbol, beta) } { beta },
        ];
    }
}

PMNetworkDef {
    var <numInputs, <numOutputs, specMap, specs, connections, springs, inputs, outputs;

    *new {
        ^super.new.init;
    }

    init {
        specMap = IdentityDictionary.new;
        specs = List.new;
        connections = List.new;
        springs = List.new;
        inputs = List.new;
        outputs = List.new;
        numInputs = 0;
        numOutputs = 0;
    }

    numConnections {
        ^springs.size;
    }

    addConnection { |a, b, spring|
        var resolvedSpring, encodedA = this.prEncodeLocatable(a), encodedB, opcode;

        (b.isNil or: { b.isKindOf(PMSpring) }).if {
            resolvedSpring = b ?? { spring } ?? { PMSpring.new };
            opcode = a.dimension + 2; // 1D -> 3 (Connection1D), 2D -> 4 (Connection2D)
            encodedB = #[];
        } {
            resolvedSpring = spring ?? { PMSpring.new };
            opcode = 5 + ((a.dimension - 1) * 2) + (b.dimension - 1); // (1,1)->5, (1,2)->6, (2,1)->7, (2,2)->8
            encodedB = this.prEncodeLocatable(b);
        };

        connections.add([opcode] ++ encodedA ++ encodedB);
        springs.add(resolvedSpring);

        ^this;
    }

    addInput { |locatable, gain = 1.0|
        var op = switch(locatable.dimension) { 1 } { 9 } { 2 } { 10 };

        inputs.add([op, this.prRegisterSpec(locatable.spec), locatable.location, gain]);
        numInputs = numInputs + 1;

        ^this;
    }

    addOutput { |locatable, gain = 1.0|
        var op = switch(locatable.dimension) { 1 } { 11 } { 2 } { 12 };

        outputs.add([op, this.prRegisterSpec(locatable.spec), locatable.location, gain]);
        numOutputs = numOutputs + 1;

        ^this;
    }

    asBytecode {
        var encodedSpecs = specs.collect({ |spec, idx| spec.asBytecode(idx) }).flatten(1);
        var encodedConnections = connections.collect({ |header, i| header ++ springs[i].asControlArray(i) }).flatten(1);

        ^encodedSpecs ++ encodedConnections ++ this.prEncodePorts(inputs, "in") ++ this.prEncodePorts(outputs, "out");
    }

    prEncodeLocatable { |locatable|
        var coords = switch(locatable.dimension)
            { 1 } { [locatable.location] }
            { 2 } { locatable.location.asArray };

        ^[this.prRegisterSpec(locatable.spec)] ++ coords;
    }

    prRegisterSpec { |spec|
        var idx = specMap[spec];

        idx.isNil.if {
            idx = specs.size;
            specMap[spec] = idx;
            specs.addAll(spec);
        };

        ^idx;
    }

    prEncodePorts { |portList, prefix|
        ^portList.collect({ |entry, idx|
            var op = entry[0];
            var specIdx = entry[1];
            var loc = entry[2];
            var gain = entry[3];
            var baseName = "%%_".format(prefix, idx);
            var coords = loc.isKindOf(Point).if {
                [
                    (loc.x.isNumber and: { UGen.buildSynthDef.notNil }).if { NamedControl.kr((baseName ++ "x").asSymbol, loc.x) } { loc.x },
                    (loc.y.isNumber and: { UGen.buildSynthDef.notNil }).if { NamedControl.kr((baseName ++ "y").asSymbol, loc.y) } { loc.y },
                ]
            } {
                [
                    (loc.isNumber and: { UGen.buildSynthDef.notNil }).if { NamedControl.kr((baseName ++ "x").asSymbol, loc) } { loc }
                ]
            };

            [op, specIdx] ++ coords ++ [gain];
        }).flatten(1);
    }
}

PMNetwork : MultiOutUGen {
    *ar { |def, inputs = #[], oversample = 1, eps0 = 1e-3, mul = 1.0, add = 0.0|
        var bytecode, inArray;

        def.isKindOf(PMNetworkDef).not.if {
            Error("PMNetwork: def must be an instance of PMNetworkDef.").throw;
        };

        bytecode = def.asBytecode;

        bytecode.isEmpty.if {
            Error("PMNetwork: PMNetworkDef has no resonators or connections.").throw;
        };

        (def.numConnections == 0).if {
            Error("PMNetwork: PMNetworkDef must have at least one connection.").throw;
        };

        inArray = inputs.asArray.flat;

        (inArray.size != def.numInputs).if {
            Error("PMNetwork: expected % audio inputs, got %.".format(def.numInputs, inArray.size)).throw;
        };

        ^this.multiNewList([
            'audio',
            def.numOutputs.max(1),
            oversample,
            eps0,
            bytecode.size,
            inArray.size
        ] ++ bytecode ++ inArray).madd(mul, add);
    }

    init { |numOutputs ... theInputs|
        inputs = theInputs;

        ^this.initOutputs(numOutputs, rate);
    }

    checkInputs {
        var audioStart = 4 + inputs[2].asInteger;

        (4 .. (audioStart - 1)).do { |i|
            var input = inputs[i];
            (input.isUGen and: { input.rate == 'audio' }).if {
                ^("bytecode input % cannot be audio rate".format(i));
            };
        };

        ^this.checkNInputs(Array.series(inputs[3].asInteger, audioStart, 1));
    }
}
