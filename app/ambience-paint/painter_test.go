package ambiencepaint

import (
	"bufio"
	"bytes"
	"encoding/binary"
	"io"
	"math"
	"strings"
	"testing"

	"forgejo.romaine.life/ordos/ambience/effects"
)

type frame struct {
	w, h, scale int
	px          []byte
}

func readFrames(t *testing.T, data []byte) []frame {
	t.Helper()
	var out []frame
	for len(data) > 0 {
		if len(data) < 16 || string(data[:4]) != "AMBF" {
			t.Fatalf("stream does not start with a frame header: % x", data[:min(16, len(data))])
		}
		f := frame{
			w:     int(binary.LittleEndian.Uint32(data[4:])),
			h:     int(binary.LittleEndian.Uint32(data[8:])),
			scale: int(binary.LittleEndian.Uint32(data[12:])),
		}
		n := f.w * f.h * 4
		if len(data) < 16+n {
			t.Fatalf("frame %dx%d is cut short: %d of %d pixel bytes", f.w, f.h, len(data)-16, n)
		}
		f.px = data[16 : 16+n]
		data = data[16+n:]
		out = append(out, f)
	}
	return out
}

func newTestPainter() (*painter, *bytes.Buffer) {
	var buf bytes.Buffer
	return newPainter(bufio.NewWriter(&buf), 12, 7), &buf
}

func TestEveryEffectStaysUnderTheLuminanceCap(t *testing.T) {
	for _, name := range effects.Names() {
		t.Run(name, func(t *testing.T) {
			p, buf := newTestPainter()
			p.handle("size 1280 720")
			p.handle("show " + name)
			// Five seconds, a frame each second, triggers and all.
			for range 5 {
				p.step(tickRate)
				p.emit()
			}
			frames := readFrames(t, buf.Bytes())
			if len(frames) != 6 {
				t.Fatalf("got %d frames, want 6", len(frames))
			}
			for _, f := range frames {
				for i := 0; i < len(f.px); i += 4 {
					r, g, b, a := f.px[i], f.px[i+1], f.px[i+2], f.px[i+3]
					if a == 0 && (r|g|b) != 0 {
						t.Fatalf("transparent pixel %d carries colour %d,%d,%d", i/4, r, g, b)
					}
					if l := luminance(r, g, b); l >= lumCap {
						t.Fatalf("pixel %d (%d,%d,%d) has luminance %.4f, want under %.2f", i/4, r, g, b, l, lumCap)
					}
				}
			}
		})
	}
}

func TestDimCapsBrightPixelsAndLeavesDarkOnes(t *testing.T) {
	px := []byte{
		255, 255, 255, 255, // white
		200, 100, 50, 255, // a bright orange
		0x3a, 0x45, 0x56, 255, // the meadow's sky at the horizon
		0, 0, 0, 0, // nothing
	}
	dim(px)
	for i := 0; i < len(px); i += 4 {
		if l := luminance(px[i], px[i+1], px[i+2]); l >= lumCap {
			t.Fatalf("pixel %d luminance %.4f after dim", i/4, l)
		}
	}
	if got := px[8:12]; !bytes.Equal(got, []byte{0x3a, 0x45, 0x56, 255}) {
		t.Fatalf("a pixel under the cap changed: % x", got)
	}
	if got := px[12:16]; !bytes.Equal(got, []byte{0, 0, 0, 0}) {
		t.Fatalf("an empty pixel changed: % x", got)
	}
	// The orange keeps its hue: its linear channels keep their ratios, to
	// within a byte's rounding.
	r, g, b := linear[px[4]], linear[px[5]], linear[px[6]]
	if want := linear[200] / linear[100]; math.Abs(r/g-want)/want > 0.06 {
		t.Fatalf("red:green went from %.3f to %.3f", want, r/g)
	}
	if want := linear[100] / linear[50]; math.Abs(g/b-want)/want > 0.06 {
		t.Fatalf("green:blue went from %.3f to %.3f", want, g/b)
	}
	if l := luminance(px[4], px[5], px[6]); l < lumCap*0.9 {
		t.Fatalf("orange dimmed to %.4f, far under the cap", l)
	}
}

func TestGridCoversTheWindowAtAWholeScale(t *testing.T) {
	p, _ := newTestPainter()
	for _, c := range []struct {
		effect      string
		sw, sh      int
		w, h, scale int
	}{
		{"meadow", 1920, 1080, 384, 216, 5},
		{"meadow", 1921, 1080, 385, 216, 5},
		{"meadow", 2560, 1440, 366, 206, 7},
		{"rain", 1920, 1080, 320, 180, 6},
		{"aurora", 1920, 1080, 384, 216, 5},
		{"meadow", 100, 50, 100, 50, 1},
	} {
		def, _ := effects.Lookup(c.effect)
		p.screenW, p.screenH = c.sw, c.sh
		w, h, scale := p.grid(def)
		if w != c.w || h != c.h || scale != c.scale {
			t.Fatalf("%s at %dx%d: grid %dx%d scale %d, want %dx%d scale %d", c.effect, c.sw, c.sh, w, h, scale, c.w, c.h, c.scale)
		}
		if w*scale < c.sw || h*scale < c.sh {
			t.Fatalf("%s at %dx%d: grid does not cover the window", c.effect, c.sw, c.sh)
		}
	}
}

func TestShowSwitchesEffectsAndResumesThem(t *testing.T) {
	p, buf := newTestPainter()
	p.handle("show meadow")
	if buf.Len() != 0 {
		t.Fatal("painted before the window's size was known")
	}
	p.handle("size 1920 1080")
	frames := readFrames(t, buf.Bytes())
	if len(frames) != 1 || frames[0].w != 384 || frames[0].scale != 5 {
		t.Fatalf("size after show: %d frames %+v, want one 384-wide meadow frame", len(frames), frames)
	}
	p.step(500)
	meadowTick := p.scenes["meadow"].rt.CurrentTick()

	buf.Reset()
	p.handle("show rain")
	frames = readFrames(t, buf.Bytes())
	if len(frames) != 1 || frames[0].w != 320 || frames[0].h != 180 || frames[0].scale != 6 {
		t.Fatalf("show rain: %d frames, want one 320x180 frame at scale 6", len(frames))
	}
	p.step(30)
	if got := p.scenes["meadow"].rt.CurrentTick(); got != meadowTick {
		t.Fatalf("the meadow stepped while rain was shown: tick %d, want %d", got, meadowTick)
	}

	buf.Reset()
	p.handle("show meadow")
	if got := p.scenes["meadow"].rt.CurrentTick(); got != meadowTick {
		t.Fatalf("showing the meadow again restarted it: tick %d, want %d", got, meadowTick)
	}
	if n := len(readFrames(t, buf.Bytes())); n != 1 {
		t.Fatalf("show meadow again wrote %d frames, want 1", n)
	}

	buf.Reset()
	p.handle("hold")
	if p.moving() || buf.Len() != 0 {
		t.Fatal("hold left the painter moving or wrote a frame")
	}
	p.handle("size 800 600")
	frames = readFrames(t, buf.Bytes())
	if len(frames) != 1 || frames[0].w != 800/3+1 || p.moving() {
		t.Fatalf("size while held: %d frames, moving %v; want one frame at the new size, still held", len(frames), p.moving())
	}
	if got := p.scenes["meadow"].rt.CurrentTick(); got != meadowTick {
		t.Fatalf("size while held stepped the meadow: tick %d, want %d", got, meadowTick)
	}

	buf.Reset()
	p.handle("show no-such-effect")
	p.handle("bogus")
	if buf.Len() != 0 || p.shown.def.Type != "meadow" {
		t.Fatal("a bad command wrote a frame or changed what is shown")
	}
}

func TestServeEndsWithStdin(t *testing.T) {
	p, buf := newTestPainter()
	err := p.serve(strings.NewReader("size 64 36\nshow meadow\nhold\n"))
	if err != io.EOF {
		t.Fatalf("serve returned %v, want io.EOF", err)
	}
	frames := readFrames(t, buf.Bytes())
	if len(frames) == 0 || frames[0].w != 64 || frames[0].h != 36 || frames[0].scale != 1 {
		t.Fatalf("got %d frames, first %+v; want a 64x36 frame at scale 1", len(frames), frames)
	}
}
