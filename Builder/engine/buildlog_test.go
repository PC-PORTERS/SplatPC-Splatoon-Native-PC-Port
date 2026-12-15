package engine

import "testing"

func TestSanitizeLogLine(t *testing.T) {
	cases := []struct {
		name string
		in   string
		want string
	}{
		{
			name: "csi_colors",
			in:   "\x1b[1;31merror:\x1b[0m undefined reference to \x1b[36m`foo'\x1b[0m",
			want: "error: undefined reference to `foo'",
		},
		{
			name: "csi_256_and_truecolor",
			in:   "\x1b[38;5;196mfail\x1b[38;2;0;255;0mpass\x1b[0m",
			want: "failpass",
		},
		{
			name: "osc_hyperlink_and_title",
			in:   "\x1b]0;Build\x07\x1b]8;;https://example.com\x1b\\link\x1b]8;;\x1b\\",
			want: "link",
		},
		{
			name: "carriage_return_overwrite",
			in:   "Downloading 10%\rDownloading 50%\rDownloading 100%",
			want: "Downloading 100%",
		},
		{
			name: "trailing_carriage_return",
			in:   "hello\r",
			want: "hello",
		},
		{
			name: "stray_control_chars",
			in:   "a\x00b\x07c\x08d\x7fe",
			want: "abcde",
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			if got := SanitizeLogLine(tc.in); got != tc.want {
				t.Errorf("SanitizeLogLine(%q) = %q, want %q", tc.in, got, tc.want)
			}
		})
	}
}

func TestErrorExcerptStripsAnsiCodes(t *testing.T) {
	var excerpt errorExcerpt
	excerpt.offer("\x1b[1;31mCMake Error\x1b[0m at CMakeLists.txt:10:")
	excerpt.offer("  \x1b[33mMissing package\x1b[0m")

	want := "CMake Error at CMakeLists.txt:10:\nMissing package"
	if got := excerpt.String(); got != want {
		t.Errorf("excerpt = %q, want %q", got, want)
	}
}
