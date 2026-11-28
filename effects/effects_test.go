package effects

import (
	"sort"
	"testing"
)

func TestAllIsSortedUniqueAndBuildsEveryEffect(t *testing.T) {
	defs := All()
	names := make([]string, 0, len(defs))
	for _, def := range defs {
		names = append(names, def.Type)
	}
	if !sort.StringsAreSorted(names) {
		t.Fatalf("All is not sorted by Type: %v", names)
	}
	Registry(defs) // panics on a name used twice
	for _, def := range defs {
		rt, err := New(def.Type, 32, 18, 1, nil)
		if err != nil {
			t.Fatalf("%s: %v", def.Type, err)
		}
		if rt.Type() != def.Type {
			t.Fatalf("%s runtime reports type %q", def.Type, rt.Type())
		}
		if def.Schema().Name != def.Type {
			t.Fatalf("%s schema is named %q", def.Type, def.Schema().Name)
		}
		rt.Step()
		rt.Resize(40, 20)
		if got := rt.Frame(); len(got) != 20 || len(got[0]) != 40 {
			t.Fatalf("%s frame after resize is %dx%d, want 40x20", def.Type, len(got[0]), len(got))
		}
	}
	if _, ok := Lookup("does-not-exist"); ok {
		t.Fatal("Lookup found an effect that does not exist")
	}
}
