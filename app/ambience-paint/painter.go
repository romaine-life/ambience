package ambiencepaint

import (
	"bufio"
	"encoding/binary"
	"fmt"
	"hash/fnv"
	"io"
	"math"
	"os"
	"strconv"
	"strings"
	"time"

	"forgejo.romaine.life/ordos/ambience/effects"
	"forgejo.romaine.life/ordos/ambience/sim"
)

const (
	// tickRate is the sims' own rate: every effect steps 60 times a second.
	tickRate = 60
	// artHeight is the grid height an effect with no calibration of its own
	// is drawn at: about a 16-bit game's screen, the meadow's target
	// (sim.MeadowArtHeight), so a 1080-line window draws each cell 5x5.
	artHeight = sim.MeadowArtHeight
	// maxCatchUp bounds the ticks one frame steps, so a stall (the PC asleep,
	// the reader not reading) moves on instead of replaying minutes at once.
	maxCatchUp = tickRate
	// lumCap is the brightest a pixel may be, as relative luminance: a fifth
	// of white's, the meadow's bound, so light text reads over every effect.
	lumCap = 0.2
)

var frameMagic = [4]byte{'A', 'M', 'B', 'F'}

// scene is one effect's sim, kept for the life of the process once shown so
// showing it again resumes where it left off.
type scene struct {
	def   effects.Definition
	rt    effects.Runtime
	w, h  int
	scale int
}

// painter holds every effect shown so far and steps only the one on show.
type painter struct {
	out  *bufio.Writer
	fps  int
	seed int64

	screenW, screenH int
	scenes           map[string]*scene
	wanted           string // the effect `show` named, made once a size is known
	shown            *scene
	running          bool

	// The clock of the shown effect since it last started moving: ticks are
	// owed at tickRate from clockStart, frames fall due at fps from it.
	clockStart  time.Time
	ticksOwed   int
	framesDue   int
	now         func() time.Time
	pixels      []byte
	failedWrite error
}

func newPainter(out *bufio.Writer, fps int, seed int64) *painter {
	if seed == 0 {
		seed = time.Now().UnixNano()
	}
	return &painter{out: out, fps: fps, seed: seed, scenes: map[string]*scene{}, now: time.Now}
}

// serve reads commands from in until it ends, painting in between.
func (p *painter) serve(in io.Reader) error {
	lines := make(chan string)
	go func() {
		s := bufio.NewScanner(in)
		for s.Scan() {
			lines <- s.Text()
		}
		close(lines)
	}()
	timer := time.NewTimer(time.Hour)
	timer.Stop()
	for {
		// Held, or nothing on show, there is no timer: the loop sleeps in
		// the channel read and costs nothing until a command arrives.
		var due <-chan time.Time
		if p.moving() {
			timer.Reset(time.Until(p.nextFrameAt()))
			due = timer.C
		}
		select {
		case line, ok := <-lines:
			timer.Stop()
			if !ok {
				return io.EOF
			}
			p.handle(line)
		case <-due:
			p.advance()
			p.emit()
		}
		if p.failedWrite != nil {
			return p.failedWrite
		}
	}
}

func (p *painter) moving() bool { return p.running && p.shown != nil }

// handle applies one command line. A bad line is reported on stderr and
// otherwise ignored: stdout is frames only.
func (p *painter) handle(line string) {
	fields := strings.Fields(line)
	if len(fields) == 0 {
		return
	}
	switch {
	case fields[0] == "size" && len(fields) == 3:
		w, errW := strconv.Atoi(fields[1])
		h, errH := strconv.Atoi(fields[2])
		if errW != nil || errH != nil || w < 1 || h < 1 {
			break
		}
		p.screenW, p.screenH = w, h
		if p.shown == nil {
			p.makeWanted()
			return
		}
		// A held window resized gets one frame at its new size, painted from
		// where it stands; it still doesn't move.
		p.fit(p.shown)
		p.emit()
		return
	case fields[0] == "show" && len(fields) == 2:
		if _, ok := effects.Lookup(fields[1]); !ok {
			fmt.Fprintf(os.Stderr, "ambience-paint: no effect %q\n", fields[1])
			return
		}
		p.wanted = fields[1]
		p.running = true
		p.makeWanted()
		return
	case fields[0] == "hold" && len(fields) == 1:
		p.running = false
		return
	}
	fmt.Fprintf(os.Stderr, "ambience-paint: unknown command %q\n", line)
}

// makeWanted puts the effect `show` named on screen once the window's size
// is known, creating its sim the first time, and paints it at once.
func (p *painter) makeWanted() {
	if p.wanted == "" || p.screenW == 0 {
		return
	}
	s, ok := p.scenes[p.wanted]
	if !ok {
		def, _ := effects.Lookup(p.wanted)
		w, h, scale := p.grid(def)
		h64 := fnv.New64a()
		h64.Write([]byte(def.Type))
		rt, err := def.NewRuntime(w, h, p.seed^int64(h64.Sum64()), nil)
		if err != nil {
			fmt.Fprintf(os.Stderr, "ambience-paint: %s: %v\n", def.Type, err)
			p.wanted = ""
			return
		}
		// A fresh-join effect starts from its intro, as a browser joining it
		// does; the rest start as built.
		if def.FreshJoin {
			rt.Trigger("intro")
		}
		s = &scene{def: def, rt: rt, w: w, h: h, scale: scale}
		p.scenes[p.wanted] = s
	}
	p.shown = s
	p.fit(s)
	p.restartClock()
	p.emit()
}

// grid is the grid an effect is drawn at for the window: enough cells to
// cover it at a whole-number scale, aiming for the effect's calibrated
// height, or artHeight for an effect with none.
func (p *painter) grid(def effects.Definition) (w, h, scale int) {
	target := def.GridHeight
	if target <= 0 {
		target = artHeight
	}
	scale = max(1, int(math.Round(float64(p.screenH)/float64(target))))
	return (p.screenW + scale - 1) / scale, (p.screenH + scale - 1) / scale, scale
}

// fit resizes a scene's sim to the window's grid if the window changed.
func (p *painter) fit(s *scene) {
	w, h, scale := p.grid(s.def)
	if w != s.w || h != s.h {
		s.rt.Resize(w, h)
	}
	s.w, s.h, s.scale = w, h, scale
}

func (p *painter) restartClock() {
	p.clockStart = p.now()
	p.ticksOwed = 0
	p.framesDue = 0
}

func (p *painter) nextFrameAt() time.Time {
	return p.clockStart.Add(time.Duration(p.framesDue+1) * time.Second / time.Duration(p.fps))
}

// advance steps the shown effect by the ticks its clock owes, at most
// maxCatchUp, and counts the frame.
func (p *painter) advance() {
	elapsed := p.now().Sub(p.clockStart)
	owed := int(elapsed * tickRate / time.Second)
	steps := owed - p.ticksOwed
	if steps > maxCatchUp {
		steps = maxCatchUp
	}
	p.step(steps)
	p.ticksOwed = owed
	p.framesDue = max(p.framesDue+1, int(elapsed*time.Duration(p.fps)/time.Second))
}

func (p *painter) step(n int) {
	for range n {
		p.shown.rt.Step()
	}
	p.shown.rt.DrainLog()
}

// emit writes the shown effect's current frame.
func (p *painter) emit() {
	if p.shown == nil || p.failedWrite != nil {
		return
	}
	s := p.shown
	n := s.w * s.h * 4
	if cap(p.pixels) < n {
		p.pixels = make([]byte, n)
	}
	px := p.pixels[:n]
	clear(px)
	paintGrid(px, s.w, s.h, s.rt.Frame())
	if o, ok := s.rt.(effects.Overlayer); ok {
		paintGrid(px, s.w, s.h, o.OverlayFrame())
	}
	dim(px)
	var head [16]byte
	copy(head[:4], frameMagic[:])
	binary.LittleEndian.PutUint32(head[4:], uint32(s.w))
	binary.LittleEndian.PutUint32(head[8:], uint32(s.h))
	binary.LittleEndian.PutUint32(head[12:], uint32(s.scale))
	if _, err := p.out.Write(head[:]); err != nil {
		p.failedWrite = err
		return
	}
	if _, err := p.out.Write(px); err != nil {
		p.failedWrite = err
		return
	}
	if err := p.out.Flush(); err != nil {
		p.failedWrite = err
	}
}

// paintGrid writes a grid's filled cells into px as opaque RGBA (the browser
// draws a cell's colour and ignores its alpha); an unfilled cell is left as
// it was, transparent unless a layer below filled it.
func paintGrid(px []byte, w, h int, grid [][]sim.Pixel) {
	for y := 0; y < h && y < len(grid); y++ {
		row := grid[y]
		for x := 0; x < w && x < len(row); x++ {
			c := row[x]
			if !c.Filled {
				continue
			}
			i := (y*w + x) * 4
			px[i], px[i+1], px[i+2], px[i+3] = c.C.R, c.C.G, c.C.B, 0xff
		}
	}
}

var linear = func() (t [256]float64) {
	for i := range t {
		v := float64(i) / 255
		if v <= 0.04045 {
			t[i] = v / 12.92
		} else {
			t[i] = math.Pow((v+0.055)/1.055, 2.4)
		}
	}
	return t
}()

func luminance(r, g, b uint8) float64 {
	return 0.2126*linear[r] + 0.7152*linear[g] + 0.0722*linear[b]
}

// encode is linear light back to an sRGB byte, rounded down so the pixel
// never ends up brighter than asked.
func encode(v float64) uint8 {
	if v <= 0.0031308 {
		v *= 12.92
	} else {
		v = 1.055*math.Pow(v, 1/2.4) - 0.055
	}
	return uint8(min(255, max(0, math.Floor(v*255))))
}

// dim caps every pixel's luminance at lumCap: a pixel at or over it has its
// linear RGB scaled down together, which keeps its hue, and one under it is
// left exactly as it is.
func dim(px []byte) {
	for i := 0; i < len(px); i += 4 {
		r, g, b := px[i], px[i+1], px[i+2]
		l := luminance(r, g, b)
		if l < lumCap {
			continue
		}
		f := lumCap * (1 - 1e-6) / l
		px[i], px[i+1], px[i+2] = encode(linear[r]*f), encode(linear[g]*f), encode(linear[b]*f)
	}
}
