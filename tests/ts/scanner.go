// Test-only adapter. Build inside the pinned tsc module for internal package access.
package main

import (
	"fmt"
	"math"
	"os"
	"strconv"
	"strings"
	"unicode/utf16"

	"github.com/microsoft/TypeScript/tsc/internal/ast"
	"github.com/microsoft/TypeScript/tsc/internal/diagnostics"
	"github.com/microsoft/TypeScript/tsc/internal/scanner"
	"github.com/microsoft/TypeScript/tsc/internal/stringutil"
)

func main() {
	if os.Args[1] == "--keywords" {
		for k := ast.KindFirstKeyword; k <= ast.KindLastKeyword; k++ {
			fmt.Println(scanner.TokenToString(k))
		}
		return
	}
	data, err := os.ReadFile(os.Args[1])
	if err != nil {
		panic(err)
	}
	s := scanner.NewScanner()
	s.SetText(string(data))
	s.SetOnError(func(d *diagnostics.Message, start, length int, args ...any) {
		fmt.Printf("error %d %d %d\n", d.Code(), start, length)
	})
	for {
		kind := s.Scan()
		label := strings.TrimPrefix(kind.String(), "Kind")
		switch {
		case kind == ast.KindStringLiteral:
			var units strings.Builder
			for value := s.TokenValue(); len(value) > 0; {
				r, size := stringutil.DecodeJSStringRune(value)
				value = value[size:]
				if r <= 0xffff {
					fmt.Fprintf(&units, " %d", r)
				} else {
					hi, lo := utf16.EncodeRune(r)
					fmt.Fprintf(&units, " %d %d", hi, lo)
				}
			}
			label += units.String()
		case kind == ast.KindNumericLiteral:
			num, err := strconv.ParseFloat(s.TokenValue(), 64)
			if err != nil {
				panic(err)
			}
			label += fmt.Sprintf(" %d", math.Float64bits(num))
		case kind == ast.KindIdentifier || kind == ast.KindPrivateIdentifier:
			label += ":" + s.TokenValue()
		case strings.HasSuffix(label, "Keyword"):
			label = "Keyword:" + scanner.TokenToString(kind)
		case strings.HasSuffix(label, "Token"):
			label = "Punct:" + scanner.TokenToString(kind)
		}
		fmt.Printf("%d %d %t %s\n", s.TokenStart(), s.TokenEnd(), s.HasPrecedingLineBreak(), label)
		if kind == ast.KindEndOfFile {
			break
		}
	}
}
