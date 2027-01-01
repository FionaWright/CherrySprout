# Path-Tracer Shaders Structure

https://diagramgen.app/tree-diagram-generator/

```
graph LR
    PathTracer("PathTracer CS") --> Core
    Core --> InitRNG
    Core --> SamplePath
    Core --> Accumulate
    Core --> GDPT{"GDPT"}
    SamplePath --> GetPrimaryRay
    SamplePath --> TracePath
    GetPrimaryRay --> Jitter{"Jitter"}
    GetPrimaryRay --> DoF{"DoF"}
    TracePath --> ComputeRayHit
    TracePath --> Miss
    TracePath --> AlphaTest{"AlphaTest"}
    TracePath --> Hit
    TracePath --> RR{"RR"}
    ComputeRayHit --> Reconstruct{"Reconstruct"}
    ComputeRayHit --> GetHitInfo
    GetHitInfo --> ExtractInterpolatedAttributes
    GetHitInfo --> ApplyMaterialTextures
    GetHitInfo --> ApplyNormalMap
    Reconstruct --> ApplyMaterialTextures
    ExtractInterpolatedAttributes --> GetTriangleArea
    ExtractInterpolatedAttributes --> ExtractBary
    ExtractInterpolatedAttributes --> ExtractVertices
    Miss --> MissEnvMap{"EnvMap"}
    MissEnvMap --> MissNEE{"NEE"}
    Miss --> DirLight{"DirLight"}
    Hit --> EvalEmission
    EvalEmission --> EmissionNEE{"NEE"}
    Hit --> HitNEE{"NEE"}
    Hit --> SampleIndirect
    HitNEE --> SampleDirect
    SampleDirect --> SDReSTIR{"ReSTIR"}
    SDReSTIR --> SampleReservoir
    SampleDirect --> SampleNEE
    SampleDirect --> Transient{"Transient"}
    SampleReservoir --> TraceShadowRes["TraceShadow"]
    SampleReservoir --> BxdfEvalRes["BxdfEval"]
    SampleIndirect --> BxdfSample
    BxdfSample --> BxDF
    BxdfEval --> BxDF
    BxDF --> MicrofacetModel
    BxDF --> Trans{"Transmission"}
    BxDF --> Aniso{"Anisotropy"}

    subgraph NEESubGraph["NEE"]
    direction LR

    SampleNEE --> SampleLight
    SampleNEE --> TraceShadow
    SampleNEE --> BxdfEval
    SampleLight --> SampleLSD
    SampleLSD --> Alias{"AliasTables"}
    SampleLSD --> BinarySearch
    SampleLight --> SampleEnvMap
    SampleEnvMap --> SampleEnvMapCDF
    SampleLight --> EvalPunctual
    EvalPunctual --> EvalPointLight
    EvalPunctual --> EvalDistantLight
    EvalPunctual --> EvalSpotLight
    SampleLight --> SampleEmissive
    SampleEmissive --> SampleBary
    TraceShadow --> ShadowAlpha{"AlphaTest"}

    end

    subgraph Gradient["Gradient Domain"]
    direction LR

    GDPT --> SampleGradients
    SampleGradients --> SampleShiftedPath
    SampleShiftedPath --> GetPrimaryRayShift["GetPrimaryRay"]
    SampleShiftedPath --> TraceShiftedPath
    TraceShiftedPath --> ComputeRayHitShift["ComputeRayHit"]
    TraceShiftedPath --> MissShift["Miss"]
    TraceShiftedPath --> BxdfEvalShift["BxDFEval"]
    TraceShiftedPath --> HitShifted
    HitShifted --> ShiftReconnect
    HitShifted --> ShiftReconnectEnvironment
    HitShifted --> ShiftHalfVector
    HitShifted --> HitShiftNEE{"NEE"}

    end

    subgraph PrePasses["Pre-Passes"]
    direction LR

    ReSTIRGen{"ReSTIR"} --> GenerateCandidates("GenerateCandidates CS")
    GenerateCandidates --> InitRNGReSTIR["InitRNG"]
    GenerateCandidates --> ReconstructReSTIR["Reconstruct"]
    GenerateCandidates --> CreateReservoir
    GenerateCandidates --> GetPrimaryRayReSTIR["GetPrimaryRay"]
    GenerateCandidates --> WRS
    WRS --> Generate
    WRS --> Target
    WRS --> PDF
    WRS --> ReservoirUpdate

    end

    classDef default fill:#DBEAFE,stroke:#2563EB,color:#1E3A8A,stroke-width:1.5px
    classDef diamond fill:#FEF3C7,stroke:#D97706,color:#92400E,stroke-width:1.5px
    classDef nee fill:#FECACA,stroke:#DC2626,color:#991B1B,stroke-width:1.5px
    classDef gradient fill:#DCFCE7,stroke:#16A34A,color:#166534,stroke-width:1.5px
    classDef restir fill:#F3E8FF,stroke:#9333EA,color:#6B21A8,stroke-width:1.5px

    class Jitter,DoF,AlphaTest,RR,Reconstruct,MissEnvMap,DirLight,SDReSTIR,Transient,Alias,Trans,Aniso,ShadowAlpha diamond

    class MissNEE,EmissionNEE,HitNEE,HitShiftNEE,SampleNEE,SampleLight,SampleLSD,BinarySearch,SampleEnvMap,SampleEnvMapCDF,EvalPunctual,EvalPointLight,EvalDistantLight,EvalSpotLight,SampleEmissive,SampleBary nee

    class GDPT,SampleGradients,SampleShiftedPath,TraceShiftedPath,HitShifted,ShiftReconnect,ShiftReconnectEnvironment,ShiftHalfVector gradient

    class SDReSTIR,SampleReservoir,ReSTIRGen,GenerateCandidates,CreateReservoir,WRS,Generate,Target,PDF,ReservoirUpdate restir
```

```
flowchart LR
    Path-Tracer --> NEE
    Path-Tracer --> ReSTIR
    ReSTIR --> ReSTIR-PT
    Path-Tracer --> Path-Guiding
    Path-Guiding --> VMM
    Path-Guiding --> Hash-Grids
    Hash-Grids --> ReSTIR-PG
    VMM --> ReSTIR-PG
    ReSTIR-PT --> ReSTIR-PG
    Path-Tracer --> GDPT
    ReSTIR --> Area-ReSTIR
    Area-ReSTIR --> ReSTIR-GPT
    GDPT --> ReSTIR-GPT
    ReSTIR-PT --> ReSTIR-GPT
    ReSTIR-PG --> ReSTIR-GPG
    ReSTIR-GPT --> ReSTIR-GPG

    classDef wip fill:#FEF3C7,stroke:#D97706,color:#92400E,stroke-width:1.5px
    classDef done fill:#DCFCE7,stroke:#16A34A,color:#166534,stroke-width:1.5px

    class Path-Tracer,ReSTIR,ReSTIR-PT,NEE,Path-Guiding,GDPT,Area-ReSTIR done
    class VMM,Hash-Grids,ReSTIR-PG,ReSTIR-GPT,ReSTIR-GPG wip
```

```
gantt
  title Final Year Project
  dateFormat YY-MM-DD
  axisFormat %b %d
  todayMarker off

  section ReSTIR-PG
  von Mises Fisher :active,  f1, 26-12-28, 12d
  von Mises Fisher :active,  f1, 27-01-17, 3d
  World Space Hash Grids :f2, after m2, 3d
  ReSTIR-PG :f3, after f2, 2d
  Debugging and Testing : f4, after f3, 4d

  section ReSTIR-GPT
  Path Vertex Buffer Refactor :m0, after f1, 2d
  Positivation :m1, after m0, 4d
  ReSTIR-GPT :m2, after m1, 7d
  Debugging and Testing : m3, after m2, 14d

  section ReSTIR-GPG
  Research and Experimentation : c1, after m3, 12d
  Debugging and Testing : c2, after c1, 10d

  section Analysis 
  Gather Metrics and Plot Data : d1, after e1, 7d

  section Presentation
  Prepare Slides : e1, 27-03-06, 9d
  Gather Feedback : e2, 27-03-10, 3d
  Possible Presentation Dates :crit, 27-03-15, 14d

  section Dissertation
  Literature Review : k0, 27-02-01, 14d
  Introduction : k01, after k0, 7d
  First Draft: k1, 27-03-01, 14d
  Gather Feedback : k2, after k1, 16d
  Final Draft : k3, after k1, 19d
  Results and Evaluation : k02, after d1, 5d
  Conclusion : k03, after k02, 3d
  Submission :milestone, crit, 27-04-08, 0d
```