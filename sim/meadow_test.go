package sim

import (
	"math"
	"reflect"
	"testing"
)

func TestMeadowSchema(t *testing.T) {
	schema := MeadowSchema()
	if schema.Name != "meadow" {
		t.Fatalf("schema name = %q, want meadow", schema.Name)
	}
	if len(schema.Knobs) == 0 {
		t.Fatal("expected meadow schema knobs")
	}
	if got := (MeadowConfig{}).withDefaults(); got.FPS != meadowFPS || got.Speed != 1 {
		t.Fatalf("zero config = %+v, want scene.rs's %d FPS at speed 1", got, meadowFPS)
	}
}

func TestMeadowScaleIsAWholeNumberNearA16BitScreen(t *testing.T) {
	for _, c := range []struct{ h, want int }{{1080, 5}, {1440, 7}, {2160, 10}, {100, 1}, {216, 1}, {360, 2}} {
		if got := meadowScaleFor(c.h); got != c.want {
			t.Fatalf("scale for %d rows = %d, want %d", c.h, got, c.want)
		}
	}
}

func TestMeadowFrameIsOpaqueAndTheSameEveryTime(t *testing.T) {
	a := NewMeadow(320, 180, 1, MeadowConfig{})
	b := NewMeadow(320, 180, 2, MeadowConfig{})
	for i := 0; i < 277; i++ {
		a.Step()
		b.Step()
	}
	ga, gb := a.GridCopy(), b.GridCopy()
	if !reflect.DeepEqual(ga, gb) {
		t.Fatal("the same tick painted two different frames")
	}
	for y, row := range ga {
		for x, p := range row {
			if !p.Filled || p.C.A != 0xff {
				t.Fatalf("pixel (%d,%d) is not opaque: %+v", x, y, p)
			}
		}
	}
}

func TestMeadowMovesInWholeSceneFrames(t *testing.T) {
	m := NewMeadow(320, 180, 1, MeadowConfig{})
	first := m.GridCopy()
	// 60 ticks a second at 8 scene frames a second: ticks 0..7 are frame 0.
	for i := 0; i < 7; i++ {
		m.Step()
	}
	if !reflect.DeepEqual(first, m.GridCopy()) {
		t.Fatal("the scene moved within one scene frame")
	}
	for i := 0; i < 4*60; i++ {
		m.Step()
	}
	if reflect.DeepEqual(first, m.GridCopy()) {
		t.Fatal("the scene did not move in four seconds")
	}
}

func TestMeadowStaysDarkEnoughForLightText(t *testing.T) {
	m := NewMeadow(384, 216, 1, MeadowConfig{})
	for i := 0; i < 100*60/meadowFPS; i++ {
		m.Step()
	}
	// Every pixel stays under a fifth of white's luminance, so at-terminal's
	// #CCCCCC text keeps at least 2.6:1 contrast over the brightest speck (a
	// butterfly), and far more over the sky and grass that fill the rest.
	lum := func(c uint8) float64 {
		v := float64(c) / 255
		if v <= 0.04045 {
			return v / 12.92
		}
		return math.Pow((v+0.055)/1.055, 2.4)
	}
	brightest := 0.0
	for _, row := range m.GridCopy() {
		for _, p := range row {
			brightest = math.Max(brightest, 0.2126*lum(p.C.R)+0.7152*lum(p.C.G)+0.0722*lum(p.C.B))
		}
	}
	if brightest >= 0.2 {
		t.Fatalf("brightest pixel %v, want under 0.2", brightest)
	}
}

func TestMeadowTallGridDrawsArtPixelsAsSquares(t *testing.T) {
	// 360 rows is scale 2: the 640x360 world grid shows the 320x180 meadow,
	// each art pixel a 2x2 square.
	big := NewMeadow(640, 360, 1, MeadowConfig{}).GridCopy()
	small := NewMeadow(320, 180, 1, MeadowConfig{}).GridCopy()
	for y, row := range big {
		for x, p := range row {
			if p != small[y/2][x/2] {
				t.Fatalf("cell (%d,%d) = %+v, want art pixel (%d,%d) %+v", x, y, p, x/2, y/2, small[y/2][x/2])
			}
		}
	}
}

func TestMeadowTinySizesPaintWithoutPanicking(t *testing.T) {
	for _, s := range [][2]int{{1, 1}, {2, 3}, {7, 1}, {1, 9}, {0, 0}} {
		m := NewMeadow(s[0], s[1], 1, MeadowConfig{})
		m.Step()
		m.GridCopy()
	}
}

func TestMeadowSnapshotRoundTrip(t *testing.T) {
	a := NewMeadow(96, 54, 99, MeadowConfig{FPS: 12, Speed: 1.5})
	for i := 0; i < 500; i++ {
		a.Step()
	}
	b := NewMeadow(96, 54, 1, MeadowConfig{FPS: 12, Speed: 1.5})
	b.RestoreSnapshot(a.Snapshot())
	if !reflect.DeepEqual(a.Snapshot(), b.Snapshot()) {
		t.Fatal("snapshot mismatch after restore")
	}
	if !reflect.DeepEqual(a.GridCopy(), b.GridCopy()) {
		t.Fatal("grid mismatch after restore")
	}
	if got := a.Snapshot().Lifecycle; got != LifecycleRunning {
		t.Fatalf("lifecycle = %q, want running", got)
	}
}
