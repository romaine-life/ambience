package sim

import "math"

// The meadow's painting, ported line for line from at-terminal's
// frontends/rioterm/src/meadow/scene.rs (ATT-33, ATT-43): one frame of the
// scene, painted in code at a low resolution so every art pixel is a block of
// screen pixels, the way a 16-bit game drew. Nothing is loaded from a file.
//
// A frame is a pure function of its number, its time and its size. The
// arithmetic is float32 throughout, as scene.rs's is, and every float to int
// conversion saturates the way Rust's `as` does (mi), so the port paints the
// same pixels.

// meadowFPS is the frames a second the scene moves at: slow, as a 16-bit
// game's idle scenery moved.
const meadowFPS = 8

// MeadowArtHeight is the art's height in pixels the scale aims for: about a
// 16-bit game's screen (224 lines), so a 1080-line window draws each art
// pixel 5x5.
const MeadowArtHeight = 216

// meadowScaleFor is how many grid cells one art pixel covers for a grid
// `height` cells tall: a whole number, so every art pixel is the same square.
func meadowScaleFor(height int) int {
	return max(mi(roundf(float32(height)/float32(MeadowArtHeight))), 1)
}

type meadowRGB [3]uint8

// The palette: dusky, low and cool, so light terminal text reads over every
// part of it. Sky top to horizon, then the hills and the meadow.
var meadowSky = [5]meadowRGB{
	{0x14, 0x1c, 0x33},
	{0x1a, 0x26, 0x40},
	{0x22, 0x31, 0x4b},
	{0x2d, 0x3c, 0x52},
	{0x3a, 0x45, 0x56},
}

var (
	meadowCloudLight   = meadowRGB{0x4e, 0x58, 0x6c}
	meadowCloudMid     = meadowRGB{0x3f, 0x48, 0x5d}
	meadowCloudShade   = meadowRGB{0x31, 0x3a, 0x50}
	meadowFarHill      = meadowRGB{0x1f, 0x33, 0x3c}
	meadowFarHillLight = meadowRGB{0x26, 0x3b, 0x42}
	meadowNearHill     = meadowRGB{0x17, 0x2e, 0x2a}
	meadowNearHillLit  = meadowRGB{0x1d, 0x37, 0x2e}
	meadowTreeDark     = meadowRGB{0x0f, 0x22, 0x1e}
	meadowTree         = meadowRGB{0x16, 0x2e, 0x25}
	meadowTreeLight    = meadowRGB{0x20, 0x3d, 0x2c}
	meadowTrunk        = meadowRGB{0x22, 0x1b, 0x1a}
	meadowGrassDark    = meadowRGB{0x14, 0x29, 0x1d}
	meadowGrass        = meadowRGB{0x27, 0x47, 0x2e}
	meadowGrassLight   = meadowRGB{0x33, 0x57, 0x35}
	meadowPollen       = meadowRGB{0x5c, 0x62, 0x55}
	meadowFringe       = meadowRGB{0x0c, 0x1a, 0x13}
	meadowPath         = meadowRGB{0x3a, 0x34, 0x2c}
	meadowPathEdge     = meadowRGB{0x2c, 0x2e, 0x26}
	meadowPathPebble   = meadowRGB{0x48, 0x42, 0x38}
)

var meadowGround = [4]meadowRGB{
	{0x1d, 0x36, 0x27},
	{0x1a, 0x31, 0x24},
	{0x17, 0x2c, 0x21},
	{0x13, 0x25, 0x1c},
}

var meadowFlowers = [4]meadowRGB{
	{0x6b, 0x4f, 0x63},
	{0x6e, 0x66, 0x47},
	{0x5d, 0x63, 0x6e},
	{0x6a, 0x52, 0x48},
}

var meadowButterflies = [3]meadowRGB{
	{0x80, 0x7a, 0x56},
	{0x72, 0x78, 0x84},
	{0x86, 0x6c, 0x7a},
}

// meadowBayer is a 4x4 ordered-dither threshold, 0..16: two neighbouring
// colours mixed in a fixed pattern instead of a smooth gradient.
var meadowBayer = [4][4]uint8{{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}}

func bayerAt(x, y int) uint8 { return meadowBayer[y&3][x&3] }

// mi is Rust's `f32 as i32`: truncates toward zero, saturates at the i32
// range, and turns NaN into 0.
func mi(f float32) int {
	switch {
	case f != f:
		return 0
	case f >= math.MaxInt32:
		return math.MaxInt32
	case f <= math.MinInt32:
		return math.MinInt32
	}
	return int(f)
}

func sinf(x float32) float32   { return float32(math.Sin(float64(x))) }
func sqrtf(x float32) float32  { return float32(math.Sqrt(float64(x))) }
func floorf(x float32) float32 { return float32(math.Floor(float64(x))) }
func ceilf(x float32) float32  { return float32(math.Ceil(float64(x))) }
func roundf(x float32) float32 { return float32(math.Round(float64(x))) }
func absf(x float32) float32   { return float32(math.Abs(float64(x))) }

func clampf(x, lo, hi float32) float32 {
	if x < lo {
		return lo
	}
	if x > hi {
		return hi
	}
	return x
}

// remEuclidf is Rust's f32::rem_euclid.
func remEuclidf(a, b float32) float32 {
	r := float32(math.Mod(float64(a), float64(b)))
	if r < 0 {
		return r + absf(b)
	}
	return r
}

func absi(x int) int {
	if x < 0 {
		return -x
	}
	return x
}

// meadowHash is a stable pseudo-random number in 0..1 for an integer
// coordinate: the same place is always the same tuft, flower or tree.
func meadowHash(x, y int, salt uint32) float32 {
	h := uint32(x)*0x8da6b343 + uint32(y)*0xd8163841 + salt*0xcb1ab31f
	h ^= h >> 13
	h *= 0x5bd1e995
	h ^= h >> 15
	return float32(h&0x00ffffff) / float32(0x01000000)
}

// meadowCanvas is one frame's art pixels being painted, RGBA8 row by row.
type meadowCanvas struct {
	w, h int
	px   []uint8
}

func (c *meadowCanvas) set(x, y int, col meadowRGB) {
	if x < 0 || y < 0 || x >= c.w || y >= c.h {
		return
	}
	i := (y*c.w + x) * 4
	c.px[i] = col[0]
	c.px[i+1] = col[1]
	c.px[i+2] = col[2]
	c.px[i+3] = 0xff
}

// paintMeadow paints frame `frame` at time t seconds of a w x h art-pixel
// scene into px, RGBA8, row by row. px must hold w*h*4 bytes. The horizon is
// laid out from the height, the meadow from the left edge, so a wider grid
// shows more of the same meadow rather than a different one.
func paintMeadow(frame uint64, t float32, w, h int, px []uint8) {
	c := &meadowCanvas{w: w, h: h, px: px}
	horizon := mi(roundf(float32(h) * 0.56))
	meadowSkyPaint(c, horizon)
	meadowClouds(c, horizon, t)
	meadowFarHills(c, horizon)
	meadowNearHills(c, horizon)
	meadowField(c, horizon, t)
	meadowButterfliesPaint(c, horizon, frame, t)
	meadowFringePaint(c, t)
	meadowPollenPaint(c, horizon, t)
}

// meadowSkyPaint: bands of the sky colours from the top to the horizon, each
// band dithered into the next.
func meadowSkyPaint(c *meadowCanvas, horizon int) {
	span := float32(max(horizon+6, 1))
	for y := 0; y < c.h; y++ {
		pos := clampf(float32(y)/span, 0, 1) * float32(len(meadowSky)-1)
		band := min(max(mi(floorf(pos)), 0), len(meadowSky)-2)
		mix := uint8(min(max(mi((pos-float32(band))*16.0), 0), 255))
		for x := 0; x < c.w; x++ {
			if bayerAt(x, y) < mix {
				c.set(x, y, meadowSky[band+1])
			} else {
				c.set(x, y, meadowSky[band])
			}
		}
	}
}

type meadowPuff struct{ dx, dy, r float32 }

// meadowClouds: drifting right at their own slow speeds and wrapping round,
// the higher ones slower, as if further away.
func meadowClouds(c *meadowCanvas, horizon int, t float32) {
	const count = 6
	wrap := float32(c.w) + 80.0
	for i := 0; i < count; i++ {
		height := meadowHash(i, 0, 11)
		y := 8.0 + height*(float32(horizon)*0.55)
		// Art pixels a second: well under one, so a cloud steps a pixel at a
		// time every few seconds.
		speed := 0.12 + 0.25*(y/float32(horizon))
		start := meadowHash(i, 1, 11) * wrap
		x := remEuclidf(start+t*speed, wrap) - 40.0
		size := 0.7 + meadowHash(i, 2, 11)*0.8
		var puffs [5]meadowPuff
		for k := range puffs {
			dx := (float32(k)-2.0)*6.0*size + (meadowHash(i, k+10, 11)-0.5)*4.0
			r := (4.0 + meadowHash(i, k+20, 11)*4.0) * size * (1.0 - float32(absi(k-2))*0.18)
			puffs[k] = meadowPuff{dx, -r * 0.45, r}
		}
		meadowCloud(c, x, y, puffs)
	}
}

func meadowCloud(c *meadowCanvas, cloudX, cloudY float32, puffs [5]meadowPuff) {
	x0, x1, y0 := float32(math.MaxFloat32), float32(-math.MaxFloat32), float32(math.MaxFloat32)
	for _, p := range puffs {
		x0 = minf(x0, p.dx-p.r)
		x1 = maxf(x1, p.dx+p.r)
		y0 = minf(y0, p.dy-p.r)
	}
	base := mi(roundf(cloudY))
	for y := mi(floorf(cloudY + y0)); y <= base; y++ {
		for x := mi(floorf(cloudX + x0)); x <= mi(ceilf(cloudX+x1)); x++ {
			px, py := float32(x)+0.5-cloudX, float32(y)+0.5-cloudY
			// How deep inside the nearest puff, and whether the pixel up and
			// to the left is outside: lit edges face the sun, top left.
			inside, lit := false, false
			for _, p := range puffs {
				d := sqrtf((px-p.dx)*(px-p.dx) + (py-p.dy)*(py-p.dy))
				if d <= p.r {
					inside = true
					lx, ly := px-1.5-p.dx, py-1.5-p.dy
					if sqrtf(lx*lx+ly*ly) > p.r-0.5 && py < p.dy {
						lit = true
					}
				}
			}
			if !inside {
				continue
			}
			col := meadowCloudMid
			switch {
			case base-y <= 1:
				col = meadowCloudShade
			case lit:
				col = meadowCloudLight
			case base-y <= 3 && bayerAt(x, y) < 8:
				col = meadowCloudShade
			}
			c.set(x, y, col)
		}
	}
}

// meadowRidge is a rolling line: a few sine waves summed, for a hill's
// outline at x.
func meadowRidge(x float32, waves [3][3]float32) float32 {
	var sum float32
	for _, w := range waves {
		sum += w[0] * sinf(x*w[1]+w[2])
	}
	return sum
}

var (
	meadowFarWaves  = [3][3]float32{{5.0, 0.031, 0.4}, {2.5, 0.083, 1.9}, {1.0, 0.21, 0.7}}
	meadowNearWaves = [3][3]float32{{4.0, 0.022, 2.6}, {2.0, 0.061, 0.3}, {0.8, 0.17, 4.1}}
)

// meadowFarHills: a soft blue-green line just above the horizon.
func meadowFarHills(c *meadowCanvas, horizon int) {
	for x := 0; x < c.w; x++ {
		top := mi(roundf(float32(horizon) - 10.0 - meadowRidge(float32(x), meadowFarWaves)))
		for y := top; y <= horizon+2; y++ {
			if y-top < 2 {
				c.set(x, y, meadowFarHillLight)
			} else {
				c.set(x, y, meadowFarHill)
			}
		}
	}
}

// meadowNearHills: darker, with round trees standing on them.
func meadowNearHills(c *meadowCanvas, horizon int) {
	topAt := func(x int) int {
		return mi(roundf(float32(horizon) - 2.0 - meadowRidge(float32(x), meadowNearWaves)))
	}
	for x := 0; x < c.w; x++ {
		top := topAt(x)
		for y := top; y <= horizon+6; y++ {
			if y-top < 1 {
				c.set(x, y, meadowNearHillLit)
			} else {
				c.set(x, y, meadowNearHill)
			}
		}
	}
	// Trees in copses: one copse of one to five trees in each 70-pixel
	// stretch that gets one, open ground between, the middle ones taller.
	const stretch = 70
	for i := 0; i <= c.w/stretch; i++ {
		if meadowHash(i, 0, 31) < 0.35 {
			continue
		}
		count := 1 + mi(meadowHash(i, 1, 31)*5.0)
		start := i*stretch + mi(meadowHash(i, 2, 31)*float32(stretch-count*7))
		for k := 0; k < count; k++ {
			x := start + k*6 + mi(meadowHash(i, k+10, 31)*3.0)
			middle := 1.0 - absf((float32(k)+0.5)/float32(count)-0.5)*2.0
			r := 2.5 + middle*2.5 + meadowHash(i, k+20, 31)*1.5
			meadowTreePaint(c, x, topAt(x)+1, r)
		}
	}
}

// meadowTreePaint: a short trunk under a canopy lit from the top left.
func meadowTreePaint(c *meadowCanvas, x, ground int, r float32) {
	trunk := mi(roundf(r*0.6)) + 1
	for y := ground - trunk; y <= ground; y++ {
		c.set(x, y, meadowTrunk)
	}
	cy := float32(ground-trunk) - r*0.7
	ri := mi(ceilf(r)) + 1
	for dy := -ri; dy <= ri; dy++ {
		for dx := -ri; dx <= ri; dx++ {
			fx, fy := float32(dx), float32(dy)
			// A canopy a little wider than tall.
			q := fx / 1.15
			d := sqrtf(q*q + fy*fy)
			if d > r {
				continue
			}
			px, py := x+dx, mi(roundf(cy))+dy
			light := fx+fy < -r*0.5
			dark := fx+fy > r*0.45 || d > r-0.8 && fy > 0.0
			col := meadowTree
			switch {
			case light && bayerAt(px, py) < 10:
				col = meadowTreeLight
			case dark:
				col = meadowTreeDark
			}
			c.set(px, py, col)
		}
	}
}

// meadowSway is how far a blade's tip leans at x and time t: a slow gust
// rolling across the meadow, -1, 0 or 1 pixel.
func meadowSway(x, y int, t float32) int {
	wave := sinf(t*1.4-float32(x)*0.06+float32(y)*0.03) + 0.5*sinf(t*0.6-float32(x)*0.021)
	switch {
	case wave > 0.85:
		return 1
	case wave < -0.95:
		return -1
	}
	return 0
}

// meadowNoise is smooth noise in 0..1: hashed lattice values blended with a
// smoothstep, so neighbouring places get similar values.
func meadowNoise(x, y float32, salt uint32) float32 {
	x0, y0 := floorf(x), floorf(y)
	fx, fy := x-x0, y-y0
	sx, sy := fx*fx*(3.0-2.0*fx), fy*fy*(3.0-2.0*fy)
	ix, iy := mi(x0), mi(y0)
	a := meadowHash(ix, iy, salt)
	b := meadowHash(ix+1, iy, salt)
	cc := meadowHash(ix, iy+1, salt)
	d := meadowHash(ix+1, iy+1, salt)
	top := a + (b-a)*sx
	bottom := cc + (d-cc)*sx
	return top + (bottom-top)*sy
}

// meadowGroundPatch is the meadow's ground at (x, depth), depth running 0 at
// the horizon to 1 at the bottom: patches are flattened by distance, as
// ground seen at a low angle is.
func meadowGroundPatch(x int, depth float32) float32 {
	stretch := 0.25 + depth*0.75
	return meadowNoise(float32(x)/(34.0*stretch), depth*9.0, 81)*0.7 +
		meadowNoise(float32(x)/(11.0*stretch), depth*26.0, 83)*0.3
}

// meadowPathAt is the path's middle and half-width at depth: it comes in
// wide at the bottom and wanders off, narrowing, towards the hills.
func meadowPathAt(w int, depth float32) (float32, float32) {
	middle := float32(w) * (0.62 + 0.12*sinf(depth*4.2+0.8) - 0.08*depth)
	half := 1.0 + depth*depth*16.0
	return middle, half
}

// meadowField: ground in light and dark patches with a dirt path through
// it, then tufts of grass and beds of flowers, larger towards the bottom as
// if nearer.
func meadowField(c *meadowCanvas, horizon int, t float32) {
	top := horizon + 3
	span := float32(max(c.h-top, 1))
	depthOf := func(y int) float32 { return clampf(float32(y-top)/span, 0, 1) }
	onPath := func(x int, depth float32) bool {
		middle, half := meadowPathAt(c.w, depth)
		return absf(float32(x)-middle) <= half
	}
	for y := top; y < c.h; y++ {
		depth := depthOf(y)
		middle, half := meadowPathAt(c.w, depth)
		for x := 0; x < c.w; x++ {
			bayer := float32(bayerAt(x, y)) / 16.0
			edge := half - absf(float32(x)-middle)
			if edge >= 0.0 {
				// Dirt, its rim dithered into the grass.
				col := meadowPath
				switch {
				case edge < 1.0 && bayer < 0.5:
					col = meadowPathEdge
				case meadowHash(x, y, 89) < 0.06:
					col = meadowPathPebble
				}
				c.set(x, y, col)
				continue
			}
			// Further is hazier: the far ground leans to the lighter tones.
			patch := meadowGroundPatch(x, depth) + (1.0-depth)*0.12
			tone := mi(clampf(patch*2.6+bayer*0.55-0.3, 0.0, 3.0))
			c.set(x, y, meadowGround[3-min(tone, 3)])
		}
	}
	// Tufts on a grid that gets coarser with nearness, painted far to near so
	// nearer ones overlap; thicker on the lighter, lusher patches.
	y := top + 1
	for y < c.h+6 {
		depth := depthOf(y)
		cellW := 5 + mi(depth*7.0)
		row := y
		cx := mi(-(meadowHash(row, 0, 41) * float32(cellW)))
		for cx < c.w+cellW {
			x := cx + mi(meadowHash(cx, row, 47)*float32(cellW))
			cx += cellW
			if onPath(x, depth) {
				continue
			}
			lush := meadowGroundPatch(x, depth)
			bed := meadowNoise(float32(x)/18.0, depth*7.0, 91)
			roll := meadowHash(x, row, 43)
			if bed > 0.66 && roll < (bed-0.66)*2.2 {
				n := len(meadowFlowers)
				col := meadowFlowers[max(mi(meadowNoise(float32(x)/40.0, depth*3.0, 59)*float32(n)), 0)%n]
				meadowFlower(c, x, y, 1+mi(depth*4.0), col, meadowSway(x, y, t))
			} else if roll < 0.15+lush*0.45 {
				blades := 1 + mi(depth*3.0)
				if lush > 0.6 {
					blades++
				}
				tall := 1 + mi(depth*5.0) + mi(meadowHash(x, row, 53)*2.0)
				meadowTuft(c, x, y, blades, tall, meadowSway(x, y, t))
			}
		}
		y += 2 + mi(depth*4.0)
	}
}

// meadowTuft: `blades` blades `tall` pixels high from (x, ground), their
// tips leaning `lean`.
func meadowTuft(c *meadowCanvas, x, ground, blades, tall, lean int) {
	for b := 0; b < blades; b++ {
		bx := x + b - blades/2
		h := tall - absi(b-blades/2)
		for k := 0; k < max(h, 1); k++ {
			y := ground - k
			// The upper half leans; the tip catches the light.
			dx := 0
			if k*2 >= h {
				dx = lean
			}
			col := meadowGrass
			switch {
			case k == h-1:
				col = meadowGrassLight
			case k == 0:
				col = meadowGrassDark
			}
			c.set(bx+dx, y, col)
		}
	}
}

// meadowFlower: a stem `tall` high and a small head.
func meadowFlower(c *meadowCanvas, x, ground, tall int, col meadowRGB, lean int) {
	for k := 0; k < tall; k++ {
		dx := 0
		if k*2 >= tall {
			dx = lean
		}
		c.set(x+dx, ground-k, meadowGrass)
	}
	hx, hy := x+lean, ground-tall
	c.set(hx, hy, col)
	if tall >= 4 {
		c.set(hx-1, hy, col)
		c.set(hx+1, hy, col)
		c.set(hx, hy-1, col)
	}
}

// meadowFringePaint: the foreground, tall dark blades along the bottom edge,
// nearest of all, swaying wider than the meadow behind them.
func meadowFringePaint(c *meadowCanvas, t float32) {
	x := mi(-(meadowHash(0, 0, 97) * 3.0))
	for x < c.w+2 {
		tall := 4 + mi(meadowNoise(float32(x)/9.0, 0.0, 99)*9.0) + mi(meadowHash(x, 1, 97)*3.0)
		lean := meadowSway(x, c.h, t)
		for k := 0; k < tall; k++ {
			// The top third leans, the tip twice as far as the rest.
			dx := 0
			if k*3 >= tall*2 {
				dx = lean
				if k == tall-1 {
					dx = lean * 2
				}
			}
			col := meadowFringe
			if k >= tall-2 {
				col = meadowGrassDark
			}
			c.set(x+dx, c.h-1-k, col)
		}
		x += 1 + mi(meadowHash(x, 2, 97)*3.0)
	}
}

// meadowButterfliesPaint: butterflies wandering over the meadow on slow
// looping paths, wings beating a few times a second.
func meadowButterfliesPaint(c *meadowCanvas, horizon int, frame uint64, t float32) {
	count := min(max(c.w/110, 2), 5)
	low := float32(horizon) + 6.0
	high := float32(c.h) - 6.0
	for i := 0; i < count; i++ {
		seed := i*7 + 3
		fx := 0.05 + 0.04*meadowHash(seed, 0, 61)
		fy := 0.11 + 0.07*meadowHash(seed, 1, 61)
		cx := meadowHash(seed, 2, 61) * float32(c.w)
		x := cx + sinf(t*fx+meadowHash(seed, 3, 61)*6.3)*float32(c.w)*0.18 + sinf(t*fx*2.7)*6.0
		mid := (low + high) * 0.5
		y := mid + sinf(t*fy+meadowHash(seed, 4, 61)*6.3)*(high-low)*0.4 + sinf(t*3.1+float32(i))*1.5
		bx, by := mi(roundf(x)), mi(roundf(y))
		col := meadowButterflies[i%len(meadowButterflies)]
		// Wings open on even beats, folded on odd: two frames, as sprites had.
		open := (frame/2+uint64(i))%2 == 0
		c.set(bx, by, meadowTrunk)
		if open {
			for _, d := range [4][2]int{{-1, -1}, {1, -1}, {-1, 0}, {1, 0}} {
				c.set(bx+d[0], by+d[1], col)
			}
		} else {
			c.set(bx, by-1, col)
		}
	}
}

// meadowPollenPaint: single specks drifting up and across the meadow.
func meadowPollenPaint(c *meadowCanvas, horizon int, t float32) {
	count := max(c.w/30, 4)
	span := float32(c.h - horizon + 20)
	for i := 0; i < count; i++ {
		x0 := meadowHash(i, 0, 71) * float32(c.w)
		rise := 0.6 + meadowHash(i, 1, 71)*0.8
		y := float32(c.h) - remEuclidf(meadowHash(i, 2, 71)*span+t*rise, span)
		x := x0 + sinf(t*0.3+float32(i))*4.0 + t*0.4
		x = remEuclidf(x, float32(c.w))
		c.set(mi(roundf(x)), mi(roundf(y)), meadowPollen)
	}
}

// minf and maxf are Rust's f32::min and f32::max (the package's own max is
// for ints).
func minf(a, b float32) float32 {
	if b < a {
		return b
	}
	return a
}

func maxf(a, b float32) float32 {
	if b > a {
		return b
	}
	return a
}
