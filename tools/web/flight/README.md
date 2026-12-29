# Landing page flight animation

The [landing page](https://romanlut.github.io/hx_espnow_rc/) renders the sky,
landscape and aircraft in the browser. The animation uses no video, image
sprites, external models or third-party rendering libraries.

## Preview locally

Run this command from the repository root, then open
[the local landing page](http://127.0.0.1:8080/) in Chrome.

```sh
python -m http.server 8080 --bind 127.0.0.1 --directory tools/web
```

The preview uses JavaScript modules, so serve it over HTTP. The landing page
works directly from the source tree. The firmware installer requires a
[packaged site](../../../doc/releases.md).

## How a frame is drawn

1. [main.js](main.js) creates a WebGL2 context on the canvas in
   [index.html](../index.html) and fills a 3D noise texture using a seeded
   random number generator.
2. [sky.js](sky.js) generates a panorama for each shot. The shader traces
   short rays through a cloud density field and samples toward the light
   to shade the clouds. The GPU caches the result. The first sky is drawn
   immediately and later skies are prepared in strips during playback.
3. [land.js](land.js) draws the field, trees and hedgerows on an offscreen
   canvas. The renderer uploads that landscape as a separate texture so
   clouds can drift independently of the ground.
4. [motion.js](motion.js) calculates the aircraft position, orientation
   and camera framing. [aircraft.js](aircraft.js) projects a 3D mesh onto a
   144 × 144 canvas and draws its faces from back to front.
5. The final shader in [sky.js](sky.js) samples the panoramas using the
   camera position and roll, composites the aircraft and adds subtle grain.

Playback targets 30 frames per second. It pauses when the tab is hidden or
the hero leaves the viewport. Reduced-motion mode holds a still frame.
Browsers without WebGL2 use a simpler Canvas 2D sky.

## Edit the flight paths

The 33.1-second loop follows three shots from the original footage.

| Time in seconds | Aircraft | Scene |
| --- | --- | --- |
| 0–10.3 | Propeller plane | Banking turn against evening clouds |
| 10.3–19.7 | Quadcopter | Climb above a field and tree line |
| 19.7–33.1 | Flying wing | Distant turn and close pass under an overcast sky |

Each shot has its own array of keyframes in `tracks` in [motion.js](motion.js).
For example, the first plane keyframe is `[0,670,284,670,284,0,17,53,-3]`.

| Array index | Meaning |
| --- | --- |
| 0 | Seconds from the start of the entire loop |
| 1–2 | Aircraft X and Y in the panorama |
| 3–4 | Aircraft X and Y in the 1280 × 720 camera view |
| 5 | Camera roll in degrees |
| 6 | Apparent aircraft span in reference pixels |
| 7 | Approach angle for a plane or viewing angle under the quadcopter rotors |
| 8 | Plane bank or quadcopter lateral tilt in degrees |
| 9 | Quadcopter yaw in degrees, omitted for fixed-wing aircraft |

To change the **flight path**, edit columns 1–2. To change only the
**camera framing**, edit columns 3–4. Coordinates increase rightward and
downward. Keep times strictly increasing within each shot.

The fixed-wing models point along the tangent of the interpolated path.
A positive approach angle brings the nose toward the viewer. The quadcopter
can travel sideways while maintaining its yaw. These poses approximate the
footage using keyframes and cubic splines. There is no aerodynamic simulation.

## Check changes

- Watch one full loop at desktop and phone widths. Check the banks, scene
  cuts and loop boundary. If the camera exposes a stretched edge, review
  the panorama `bounds` in [sky.js](sky.js).
- In Chrome DevTools, check that the five JavaScript modules load and that
  the hero makes no video request.
- Use the Rendering panel to emulate `prefers-reduced-motion: reduce` and
  confirm the aircraft holds still.

The [Pages workflow](../../../.github/workflows/pages.yml) runs
[tools/package.py](../../package.py) to copy the JavaScript modules into
the published site and remove any legacy `hero.mp4` from the firmware archive.
