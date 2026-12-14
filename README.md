# XD DepthFX

GPU-accelerated **Blur, Frosted Glass Card, 3D Drop Shadow, and Neon Outer Glow** video filter plugin for **OBS Studio 33+**.

Engineered to pair seamlessly with **ShapeShift** (or any Chroma Key, PNG overlay, Text, or Display Capture source) by automatically tracing source alpha channels with multi-pass Dual-Kawase GPU blur.

---

## Features

- **3D Drop Shadow**
  - Smooth GPU-blurred shadow following exact source or ShapeShift silhouette alpha
  - Independent `Offset X`, `Offset Y`, `Softness (Blur)`, `Spread (%)`, `Opacity`, and `RGBA Color`
- **Neon Outer Glow & Animated RGB**
  - `Solid Neon Color`, `Dual-Color Gradient`, and `Animated RGB Pulse` modes
  - Adjustable `Glow Radius`, `Glow Intensity (up to 300%)`, dual colors, and RGB cycle speed
- **Blur & Frosted Glass Card**
  - `Blur Whole Source`: creamy Dual-Kawase GPU blur up to `64px` with color tinting (ideal for background gameplay/browsers)
  - `Frosted Glass Card Backing`: sleek rounded glassmorphic panel with edge highlight rim behind facecams or widgets
- **Dynamic Canvas Extension**
  - Optional `Extend Source Canvas` expands filter bounds automatically so soft drop shadows and outer glows never clip on cropped sources
- **Cross-Platform OBS 33 Native Builds**
  - Windows (`x64` `.msi` installer & portable `.zip`), macOS (`Universal` `.pkg`), and Linux (`OBS 33` `.deb` & `.tar.xz`)

---

## Best Setup With ShapeShift

1. Add **ShapeShift** first to your Webcam / Video Capture source (`Filters -> Effect Filters -> + -> ShapeShift`) to mask it into a Circle, Squircle, Diagonal Cut, or Shield.
2. Add **XD DepthFX** right **below** ShapeShift in **Effect Filters** (`+ -> XD DepthFX (Blur, Glow & Drop Shadow)`).
3. Your soft 3D shadow and neon outer glow automatically hug the exact masked silhouette!
