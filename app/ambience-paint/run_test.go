package ambiencepaint

import "testing"

// Run is the role's whole entry: its words decide, and it returns the exit code
// rather than ending the process (one ordos process runs one role).
func TestRunAnswersWithItsExitCode(t *testing.T) {
	for _, c := range []struct {
		args []string
		want int
	}{
		{[]string{"version"}, 0},
		{[]string{"list"}, 0},
		{[]string{"paint-everything"}, 2},
		{[]string{"-fps", "0"}, 2},
		{[]string{"-no-such-flag"}, 2},
	} {
		if got := Run(c.args); got != c.want {
			t.Errorf("Run(%q) = %d, want %d", c.args, got, c.want)
		}
	}
}
