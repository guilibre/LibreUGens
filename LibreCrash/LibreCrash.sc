LibreCrash : UGen {
    *ar { |
        exc,
        atk = 0.98, fb = 0.02,
        ap_sh = 0.9, ap_dec = 0.98, ap_del = 0.031,
        env_atk = 0.01, env_rel = 0.01,
        mul = 1, add = 0
        |
        ^this.multiNew(\audio,
            exc,
            atk, fb,
            ap_sh, ap_dec, ap_del,
            env_atk, env_rel,
        ).madd(mul, add)
    }
}
