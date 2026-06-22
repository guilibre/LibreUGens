LibreGranular : UGen {
    *ar { |sig, gate = 1, trig = 0, offset = 0.1, duration = 0.1,
              speed = 1, maxGrains = 8, bufSize = 2|
        ^this.multiNew(\audio, sig, gate, trig, offset, duration,
            speed, maxGrains, bufSize)
    }
}
