# ReSTIR PG

Core idea is we want to use ReSTIR samples (post spatio-temporal reuse) to guide further initial candidates. This done with a guiding data structure.

Since final ReSTIR PT samples are ALREADY "guided" in ideal directions, we can just use p(wi) at each vertex as an appoximation for the flux!! 
    Smart!

The data structure is slightly different, spatial tree is replaced with world space hash grid. Quad trees are replaced by VMM
    Directional only uses 2D (cosTheta, phi of wi)

p(wi) = \int p(wi | wo) p(wo) d_wo
    Multiply the conditional by the wi probability in the previous vertex
    Only true when integrated over full sphere

For diffuse surfaces:
    p(wi) = brdf() Li(wi) NdL

For specular surfaces:
    idk? Same? 

Non uniform spatial hash grid from Pantaleoni 2020, BSDF ID is encoded into the hash function so cells with the same BSDF are grouped together
    Is BSDF ID == Lobe Tag? Or actual BSDF for which I have only one
    Learn how a hash grid works, does it change over time? I guess it might? How does that work in real-time then? What is the subdivision threshold, is there pruning?

VMM uses 4 components, EM algorithm

They use alpha=0.5, no need for Adam

They disabled RR for their tests and capped bounce count. Why? Does RR stop being as useful when using certain techniques?
They also use ReSTIR DI on top of ReSTIR PT

## TODO

Implement spatial hash grid to replace binary tree

Implement vMF mixture models to replace quad trees (See parallax paper)

Refactor PG to have real-time mode 

Have ReSTIR PT splat vertices after each frame