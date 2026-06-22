LibreRingMod : UGen {
    *ar {
        |
        carrier, modulator,
        diodeBias = 0.1, leakthrough = 0,
        lpfFreq = 18000, hpfFreq = 20,
        mul = 1, add = 0
        |
        ^this.multiNew(\audio, carrier, modulator, diodeBias, leakthrough, lpfFreq, hpfFreq).madd(mul, add)
    }
}
