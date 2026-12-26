# Parametric CAD

History-based, feature-based modelling: a sketch, then features in order (extrude, revolve, fillet ...). Every
dimension can be changed later, and the model rebuilds. This is the industry standard for engineering parts. It is what
4D CASE's SOLID workspace and history timeline are.

## Rules

- **Design intent first.** Decide which dimensions drive the part and how it should react when they change, before
  drawing. A part placed from the wrong reference breaks or moves when the base changes. Design intent costs more time
  up front and saves it at every change.
- **Skeleton / top-down.** Put the product's key geometry in one master: a layout sketch, key planes, envelope solids.
  Every part takes its references from the master, never from each other. One change in the layout then updates every
  part that uses it.
  - For a vehicle the skeleton is: the wheelbase, both axles, ground, steering axis (rake, trail), swingarm pivot, seat
    height, and the outline curves of the views.
- **Master parameters.** A small set of named values (wheelbase, wheel sizes, rake, track widths). Everything else is
  expressed from them. Keep equations simple.
- **Few, stable references.** Reference origin planes, the skeleton, or sketches. Avoid edges and faces that a later fillet
  or boolean renames (topological naming).
- **Order features from coarse to fine.** Main body, then cuts and holes, then fillets and chamfers last. Cosmetic
  features go at the end, where suppressing them breaks nothing.
- **Name and group.** Bodies, features and folders named for what they are; colours by group. Anyone opening the model
  must understand it.
- **Fully constrain sketches** that carry intent; leave construction sketches loose only when they are throw-away.

## In 4D CASE

- History timeline, branches, sketches with constraints, extrude / revolve / sweep / loft / fillet / chamfer / shell,
  construction planes: all present.
- Claude's builds are **parametric in effect but not in intent**. Generated steps use absolute numbers from the drawing.
  The archetype (`library/archetypes`) holds the parameters, and the generator rebuilds from them. A change means
  regenerating, not editing a dimension in the history.
  - Next: write the skeleton into the model (a layout sketch with the axles, ground and steering axis, plus user
    parameters) and reference it (backlog.md #6).
- Naming and groups: done in every build (`body.rename`, `body.group`, colours).

## Sources

- PTC, *What is design intent?* https://www.ptc.com/en/blogs/cad/design-intent-explained
- Onshape, *Build flexible parametric CAD models*: https://www.onshape.com/en/blog/build-flexible-parametric-cad-models-adapt-change
- Onshape, layout (skeleton) sketches in multi-part studios: https://www.onshape.com/en/blog/flexible-parametric-design-part-studio-configurations
- Novedge, *Master parameters, skeleton-first modelling, datum anchors*: https://novedge.com/blogs/design-news/discipline-in-parametrics-master-parameters-skeleton-first-modeling-datum-anchors-and-rule-based-automation
- Contero et al., formal CAD modelling strategies (CAD 2016 preprint): https://riunet.upv.es/bitstream/10251/82267/3/CAD%202016%20preprint%20M%20Contero.pdf
