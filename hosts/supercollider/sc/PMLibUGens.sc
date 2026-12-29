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
        value.isNumber.not.if {
            Error("Location must be a number between 0.0 and 1.0.").throw;
        };

        location = value.clip(0.0, 1.0);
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
            { value.isArray and: { value.size == 2 } and: { value.every(_.isNumber) } } { value.asPoint }
            { Error("Location must be a Point or a 2-element Array of numbers between 0.0 and 1.0.").throw };

        location = point.x.clip(0.0, 1.0)@point.y.clip(0.0, 1.0);
    }

    dimension {
        ^2;
    }
}

PMResonator : PMDimensionable {
    var <gamma, <kappa, <sigma0, <sigma1, <mass, maxModes;

    *new { |gamma = 100.0, kappa = 0.1, sigma0 = 0.65, sigma1 = 0.005, mass = 0.01, maxModes = 150|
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
        (value < 0.0).if {
            Error("Gamma must be non-negative.").throw;
        };

        gamma = value;
    }

    kappa_ { |value|
        (value < 0.0).if {
            Error("Kappa must be non-negative.").throw;
        };

        kappa = value;
    }

    sigma0_ { |value|
        (value < 0.0).if {
            Error("Sigma0 must be non-negative.").throw;
        };

        sigma0 = value;
    }

    sigma1_ { |value|
        (value < 0.0).if {
            Error("Sigma1 must be non-negative.").throw;
        };

        sigma1 = value;
    }

    mass_ { |value|
        (value <= 0.0).if {
            Error("M must be strictly positive.").throw;
        };

        mass = value;
    }

    maxModes {
        ^maxModes.asInteger;
    }

    maxModes_ { |value|
        (value <= 0).if {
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
}

PMResonator1D : PMResonator {
    dimension {
        ^1;
    }

    at { |location|
        ^PMLocatable1D(this, location);
    }

    asBytecode {
        ^[1, this.maxModes, gamma, kappa, sigma0, sigma1, mass];
    }
}

PMResonator2D : PMResonator {
    var <eps;

    *new { |gamma = 100.0, kappa = 0.1, sigma0 = 0.65, sigma1 = 0.005, mass = 0.01, eps = 1.0, maxModes = 150|
        ^super.new(gamma, kappa, sigma0, sigma1, mass, maxModes).initEps(eps);
    }

    initEps { |eps|
        this.eps = eps;
    }

    eps_ { |value|
        (value <= 0.0).if {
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

    asBytecode {
        ^[2, this.maxModes, gamma, kappa, sigma0, sigma1, mass, eps];
    }
}

PMSpring {
    var <k, <gamma, <beta;

    *new { |k = 1000.0, gamma = 1.1, beta = 0.0|
        ^super.new.init(k, gamma, beta);
    }

    init { |k, gamma, beta|
        this.k = k;
        this.gamma = gamma;
        this.beta = beta;
    }

    k_ { |value|
        value.inclusivelyBetween(0.0, 1e15).not.if {
            Error("Stiffness coefficient K must be between 0 and 1e15.").throw;
        };

        k = value;
    }

    gamma_ { |value|
        value.inclusivelyBetween(1e-6, 100.0).not.if {
            Error("Nonlinear exponent gamma must be between 1e-6 and 100.").throw;
        };

        gamma = value;
    }

    beta_ { |value|
        value.inclusivelyBetween(0, 1e6).not.if {
            Error("Gap beta must be between 0 and 1e6.").throw;
        };

        beta = value;
    }
}

PMNetworkDef {
    var <numInputs, <numOutputs, specMap, specs, connections, springs, ios;

    *new {
        ^super.new.init;
    }

    init {
        specMap = IdentityDictionary.new;
        specs = List.new;
        connections = List.new;
        springs = List.new;
        ios = List.new;
        numInputs = 0;
        numOutputs = 0;
    }

    numConnections {
        ^springs.size;
    }

    addConnection { |a, b, spring|
        var idxA, idxB, resolvedSpring;

        idxA = this.prRegisterSpec(a.spec);

        (b.isNil or: { b.isKindOf(PMSpring) }).if {
            resolvedSpring = b ?? { spring } ?? { PMSpring.new };

            connections.addAll(
                switch(a.dimension)
                { 1 } { [3, idxA, a.location, resolvedSpring.k, resolvedSpring.gamma, resolvedSpring.beta] }
                { 2 } { [4, idxA] ++ a.location.asArray ++ [resolvedSpring.k, resolvedSpring.gamma, resolvedSpring.beta] }
            );
        } {
            resolvedSpring = spring ?? { PMSpring.new };
            idxB = this.prRegisterSpec(b.spec);

            connections.addAll(
                switch(a.dimension)
                { 1 } {
                    switch(b.dimension)
                    { 1 } { [5, idxA, a.location, idxB, b.location, resolvedSpring.k, resolvedSpring.gamma, resolvedSpring.beta] }
                    { 2 } { [6, idxA, a.location, idxB] ++ b.location.asArray ++ [resolvedSpring.k, resolvedSpring.gamma, resolvedSpring.beta] }
                }
                { 2 } {
                    switch(b.dimension)
                    { 1 } { [7, idxA] ++ a.location.asArray ++ [idxB, b.location, resolvedSpring.k, resolvedSpring.gamma, resolvedSpring.beta] }
                    { 2 } { [8, idxA] ++ a.location.asArray ++ [idxB] ++ b.location.asArray ++ [resolvedSpring.k, resolvedSpring.gamma, resolvedSpring.beta] }
                }
            );
        };

        springs.add(resolvedSpring);

        ^this;
    }

    addInput { |locatable, gain = 1.0|
        this.prAddPort(locatable, gain, 9, 10);

        numInputs = numInputs + 1;

        ^this;
    }

    addOutput { |locatable, gain = 1.0|
        this.prAddPort(locatable, gain, 11, 12);

        numOutputs = numOutputs + 1;

        ^this;
    }

    asBytecode {
        ^Array.newFrom(specs) ++ Array.newFrom(connections) ++ Array.newFrom(ios);
    }

    prRegisterSpec { |spec|
        var idx = specMap[spec];

        idx.isNil.if {
            idx = specMap.size;
            specMap[spec] = idx;
            specs.addAll(spec.asBytecode);
        };

        ^idx;
    }

    prAddPort { |locatable, gain, op1D, op2D|
        var idx = this.prRegisterSpec(locatable.spec);

        ios.addAll(
            switch(locatable.dimension)
            { 1 } { [op1D, idx, locatable.location, gain] }
            { 2 } { [op2D, idx] ++ locatable.location.asArray ++ [gain] }
        );

        ^this;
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
        var numAudioInputs = inputs[3].asInteger;
        var audioStart = 4 + inputs[2].asInteger;

        ^this.checkNInputs(Array.series(numAudioInputs, audioStart, 1));
    }
}
