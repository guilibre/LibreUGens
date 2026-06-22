LibrePluck : UGen {
    *ar {
        |
        excitation = 0, freq = 440, attenuation = 0.99, minFreq = 20, pickPosition = 0.8, oversampling = 4,
        bodyModes = nil, filterSpecArray = nil,
        mul = 1,
        add = 0
        |
        var bm = (bodyModes ?? { [] }).flat;
        var spec = filterSpecArray ?? { [[], [], [], []] };
        var s0, s1, s2, s3, p2b, b2p, p2n, n2p;
        spec = if (spec.isKindOf(Array)) { spec } { spec.asArray };
        s0 = spec[0] ?? { [] };
        s1 = spec[1] ?? { [] };
        s2 = spec[2] ?? { [] };
        s3 = spec[3] ?? { [] };
        p2b = s0.flat; b2p = s1.flat;
        p2n = s2.flat; n2p = s3.flat;
        ^super.new.rate_(\audio).addToSynth.init(
            [excitation, freq, attenuation, minFreq, pickPosition, oversampling,
             s0.size, s1.size, s2.size, s3.size]
            ++ p2b ++ b2p ++ p2n ++ n2p
            ++ [bm.size / 3]
            ++ bm
        ).madd(mul, add)
    }

    init { arg theInputs;
        inputs = theInputs;
    }
}
