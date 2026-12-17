# LC Canonical (Ladder) Filters

## Overview

Classical lumped-element filter topology using inductors and capacitors arranged in a ladder network. Supports all four filter classes: lowpass, highpass, bandpass, and bandstop.

## Principle

Normalized lowpass prototype coefficients are transformed into actual component values based on the desired filter type. The network can begin with either a shunt or series element, yielding first-series or first shunt topologies.

## Topology Options

### CLC (1st shunt)
Begins with a shunt capacitor (to ground).

**Lowpass:**
```
Input ──┬──[L]──┬──[L]──┬── Output
        │       │       │
       [C]     [C]     [C]
        │       │       │
       GND     GND     GND
```

### LCL (1st series)
Begins with a series inductor.

**Lowpass:**
```
Input ──[L]──┬──[L]──┬──[L]── Output
             │       │
            [C]     [C]
             │       │
            GND     GND
```

## Design Equations

### Lowpass

Element values are scaled from the normalized prototype:

**Shunt capacitor:**
```{math}
C = gₖ / (2π × fc × Z₀)
```

**Series inductor:**
```{math}
L = gₖ × Z₀ / (2π × fc)
```

### Highpass

Inductors and capacitors swap roles (dual network):

**Shunt inductor:**
```{math}
L = Z₀ / (2π × fc × gₖ)
```

**Series capacitor:**
```{math}
C = 1 / (2π × fc × gₖ × Z₀)
```

### Bandpass

Each lowpass element is replaced by a series or parallel resonant circuit:

**Series inductor →** series LC resonator:
```{math}
Lₛ = gₖ × Z₀ / (2π × BW)
Cₛ = BW / (gₖ × Z₀ × (2π × fc)²)
```

**Shunt capacitor →** parallel LC resonator:
```{math}
Cₚ = gₖ / (2π × BW × Z₀)
Lₚ = BW × Z₀ / (gₖ × (2π × fc)²)
```

### Bandstop

Each lowpass element is replaced by its dual resonator:

**Series inductor →** parallel LC resonator (series arm):
```{math}
Lₚ = gₖ × Z₀ × BW / ((2π × fc)²)
Cₚ = 1 / (gₖ × Z₀ × 2π × BW)
```

**Shunt capacitor →** series LC resonator (shunt arm):
```{math}
Lₛ = Z₀ / (gₖ × 2π × BW)
Cₛ = gₖ × BW / (Z₀ × (2π × fc)²)
```

Where:

| Parameter | Description |
|-----------|-------------|
|**fc**|Cutoff frequency (LP/HP) or center frequency (BP/BS)|
|**BW**|Bandwidth (BP/BS)|
|**Z₀**|System impedance|
|**gₖ**|Normalized lowpass prototype coefficients|

## Responses with Transmission Zeros

Chebyshev II and Generalized Chebyshev responses have finite transmission zeros, so their prototype is not a list of gₖ values. It is a lowpass ladder with resonant arms, obtained by Darlington synthesis:

```
Input ──┬────[L₁ ∥ C₁]────┬────[L₂ ∥ C₂]────┬── Output
        │                 │                 │
       [Cs₀]            [Cs₁]             [Cs₂]
        │                 │                 │
       GND               GND               GND
```

Each series arm is an inductor in parallel with a capacitor that resonates at a transmission zero. If an arm has no capacitor, it is a plain series inductor (zero at infinity). The 1st series (dual) topology swaps series and shunt branches.

**Frequency transformation:** the lowpass, highpass, bandpass and bandstop equations above are applied element by element. Every prototype inductor and capacitor, including those of the arms, is replaced by its transformed equivalent.

**Odd orders only.** Even-order versions of these responses can't be realized as an LC ladder with equal terminations (they need a transformer or unequal terminations), so only odd orders (3 – 11) are offered.

### Chebyshev II

| Parameter | Meaning |
|-----------|---------|
| fc (LP/HP) | Stopband edge, where the attenuation reaches As |
| BW (BP/BS) | Width of the band where the attenuation reaches As |
| Stopband attenuation | 5 – 150 dB |

The zeros are at ωₖ = ωₛ / cos(π(2k-1)/(2N)). In this implementation, the topology options are labelled Min L / Min C.

**Realizability.** A ladder with positive element values exists only if the stopband attenuation is high enough for the order. Approximate minimum values:

| Order | 3 | 5 | 7 | 9 | 11 |
|-------|---|---|---|---|----|
| Min. As (dB) | any | 25 | 45 | 60 | 80 |

If the specification is not realizable, the tool shows the minimum attenuation and keeps the previous schematic.

### Generalized Chebyshev

| Parameter | Meaning |
|-----------|---------|
| fc (LP/HP) | Passband edge (end of the ripple band) |
| BW (BP/BS) | Passband (ripple) bandwidth |
| Ripple | 0.01 – 2 dB |
| Transmission zeros | Up to (N−1)/2 finite zeros |

**Transmission zeros table.** The zeros are edited in a table below the response settings: add a zero, edit its frequency and unit, or remove it with ×. The *Norm.* column shows the zero normalized to the passband edge (see below), and it must be greater than 1. Until the table is edited, it shows two default zeros (at 1.5 and 2.5 times the passband edge, limited by the order) that follow fc and BW. *Defaults* restores them, and they are also restored when the filter class changes.

**Normalized zero frequency.** With δ = BW / fc:

| Class | Normalized frequency of a zero at f |
|-------|-------------------------------------|
| Lowpass | f / fc |
| Highpass | fc / f |
| Bandpass | \|f/fc − fc/f\| / δ |
| Bandstop | δ / \|f/fc − fc/f\| |

In bandpass and bandstop filters, each zero defines a pair that is symmetric around fc (geometric symmetry).

The tool reports an error and keeps the previous schematic if a zero is inside the passband, two zeros are too close, there are more zeros than (N−1)/2, or no ladder with positive element values exists for the given zeros. In the last case, move the zeros away from the passband, use fewer zeros or increase the order.

## Input Parameters

| Parameter | Range | Default | Description |
|-----------|-------|---------|-------------|
| Cutoff freq (fc) | — | 1 GHz | LP/HP cutoff |
| Center freq (fc) | — | 2 GHz | BP/BS center |
| Bandwidth (BW) | — | 400 MHz | BP/BS bandwidth |
| Order (N) | 2 – 10 | 3 | Number of elements. Chebyshev II and Generalized Chebyshev: odd, 3 – 11 |
| Topology | CLC / LCL | CLC | Shunt-first or series-first |
| Ripple | 0.01 – 2 dB | 0.01 dB | Chebyshev and Generalized Chebyshev |
| Stopband attenuation | 5 – 150 dB | 30 dB | Chebyshev II |
| Transmission zeros | 0 – (N−1)/2 | 2 (limited by order) | Generalized Chebyshev. Edited in a table |

## Semilumped Option

For lowpass and highpass filters, shunt capacitors and/or series inductors can be replaced by transmission line sections to create a hybrid lumped/distributed implementation.

Chebyshev II is also available in the semilumped implementation.

**Shunt capacitor replacement:**
```{math}
l_C = (λ₀ / 2π) × arcsin(2π × fc × Z_min × C)
```

**Series inductor replacement:**
```{math}
l_L = (λ₀ / 2π) × arcsin(2π × fc × L / Z_max)
```

Where:

| Parameter | Description |
|-----------|-------------|
|**Z_min**|Minimum realizable impedance (e.g., 10 Ω)|
|**Z_max**|Maximum realizable impedance (e.g., 120 Ω)|


## References

[1] "Handbook of Filter Synthesis", Anatol I. Zverev. John Wiley and Sons Inc. 1967

[2] S. Darlington, "Synthesis of reactance 4-poles which produce prescribed insertion loss characteristics", Journal of Mathematics and Physics, vol. 18, pp. 257-353, 1939.

[3] R. J. Cameron, "General coupling matrix synthesis methods for Chebyshev filtering functions", IEEE Transactions on Microwave Theory and Techniques, vol. 47, no. 4, pp. 433-442, April 1999.

[4] A. B. Williams and F. J. Taylor, "Electronic Filter Design Handbook", McGraw-Hill.

## See Also

```{toctree}
:maxdepth: 1
/RFCircuitSynthesis/index
/RFCircuitSynthesis/Filters/index
```
