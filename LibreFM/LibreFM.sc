LibreFM : UGen {
    *ar { |freq = 440, feedback = 0, mul = 1, add = 0|
        ^this.multiNew(\audio, freq, feedback).madd(mul, add)
    }
}
