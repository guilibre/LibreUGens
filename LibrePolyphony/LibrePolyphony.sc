LibrePolyphony : MultiOutUGen {
    *kr { |sig, ampThresh = 0.02, minFreq = 80, maxFreq = 1100,
             holdTime = 0.15, keyDecay = 8.0, registerSmoothing = 6,
             onsetStability = 0.03, chordInertia = 1.0, maxChordTime = 0,
             key = -1, mode = 0|
        if(sig.rate != \audio) {
            Error("LibrePolyphony: sig must be audio rate, got %".format(sig.rate)).throw
        };
        ^this.multiNew(\control, sig, ampThresh, minFreq, maxFreq,
            holdTime, keyDecay, registerSmoothing, onsetStability,
            chordInertia, maxChordTime, key ? -1, mode ? 0)
    }

    *voices { |sig, ampThresh = 0.02, minFreq = 80, maxFreq = 1100,
             holdTime = 0.15, keyDecay = 8.0, registerSmoothing = 6,
             onsetStability = 0.03, chordInertia = 1.0, maxChordTime = 0,
             key = -1, mode = 0|
        ^this.prNamed(this.kr(sig, ampThresh, minFreq, maxFreq,
            holdTime, keyDecay, registerSmoothing, onsetStability,
            chordInertia, maxChordTime, key, mode))
    }

    *prNamed { |outs|
        var all;
        if(outs[0].isArray) { ^outs.collect { |o| this.prNamed(o) } };
        all = outs.keep(12).clump(3).collect { |v|
            (freq: v[0], gate: v[1], trig: v[2])
        };
        ^(
            soprano: all[0], alto: all[1], tenor: all[2], bass: all[3],
            all: all,
            tonic: outs[12], mode: outs[13],
            chord: (root: outs[14], quality: outs[15]),
            confidence: outs[16],
            melodyRole: outs[17]
        )
    }

    init { |... theInputs|
        inputs = theInputs;
        // [freqSoprano, gateSoprano, trigSoprano,
        //  freqAlto, gateAlto, trigAlto,
        //  freqTenor, gateTenor, trigTenor,
        //  freqBass, gateBass, trigBass,
        //  tonic, mode, chordRoot, chordQuality, confidence, melodyRole]
        ^this.initOutputs(18, rate)
    }
}
