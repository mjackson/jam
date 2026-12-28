// Shared by the single-file and corpus oracles. Keep the trace formats identical.
package main

import (
	"bufio"
	"fmt"
	"io"
	"os"
	"strings"

	"github.com/microsoft/TypeScript/tsc/internal/ast"
	"github.com/microsoft/TypeScript/tsc/internal/binder"
	"github.com/microsoft/TypeScript/tsc/internal/core"
	"github.com/microsoft/TypeScript/tsc/internal/parser"
	"github.com/microsoft/TypeScript/tsc/internal/scanner"
	"github.com/microsoft/TypeScript/tsc/internal/tspath"
)

// These operators and declaration flags are fields rather than child tokens.
func operator(n *ast.Node) string {
	switch n.Kind {
	case ast.KindPrefixUnaryExpression:
		return scanner.TokenToString(n.AsPrefixUnaryExpression().Operator)
	case ast.KindPostfixUnaryExpression:
		return scanner.TokenToString(n.AsPostfixUnaryExpression().Operator)
	case ast.KindHeritageClause:
		return scanner.TokenToString(n.AsHeritageClause().Token)
	case ast.KindTypeOperator:
		return scanner.TokenToString(n.AsTypeOperatorNode().Operator)
	case ast.KindVariableDeclarationList:
		// AwaitUsing combines the Using and Const bits.
		switch n.Flags & ast.NodeFlagsBlockScoped {
		case ast.NodeFlagsAwaitUsing:
			return "await using"
		case ast.NodeFlagsUsing:
			return "using"
		}
		if n.Flags&ast.NodeFlagsConst != 0 {
			return "const"
		}
		if n.Flags&ast.NodeFlagsLet != 0 {
			return "let"
		}
		return "var"
	case ast.KindVariableDeclaration:
		if n.AsVariableDeclaration().Initializer != nil {
			return "="
		}
	}
	return ""
}

func oneFile(trace func(*ast.SourceFile, io.Writer)) {
	data, err := os.ReadFile(os.Args[1])
	if err != nil {
		panic(err)
	}
	name := tspath.RootedFilePathFromNormalized("/" + os.Args[2])
	file := parser.ParseSourceFile(ast.SourceFileParseOptions{FileName: name, PathKey: tspath.PathKey(name)}, string(data), core.GetScriptKindFromFileName(name))
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	trace(file, out)
}

func writeSyntax(file *ast.SourceFile, out io.Writer) {
	var visit func(*ast.Node, int)
	visit = func(n *ast.Node, depth int) {
		fmt.Fprintf(out, "%d %s %d %d", depth, strings.TrimPrefix(n.Kind.String(), "Kind"), n.Pos(), n.End())
		if op := operator(n); op != "" {
			fmt.Fprint(out, " ", op)
		}
		fmt.Fprintln(out)
		n.ForEachChild(func(child *ast.Node) bool {
			visit(child, depth+1)
			return false
		})
	}
	visit(file.AsNode(), 0)
	for _, d := range file.Diagnostics() {
		fmt.Fprintf(out, "error %d %d %d\n", d.Code(), d.Pos(), d.End())
	}
}

func nodeID(n *ast.Node) string {
	return fmt.Sprintf("%s:%d:%d", strings.TrimPrefix(n.Kind.String(), "Kind"), n.Pos(), n.End())
}

func writeBindings(file *ast.SourceFile, out io.Writer) {
	binder.BindSourceFile(file)
	table := func(owner *ast.Node, kind string, symbols ast.SymbolTable) {
		if symbols == nil {
			return
		}
		for key, s := range symbols.All() {
			// Internal names use a non-UTF-8 prefix. Private names also contain
			// a compiler-specific class ID, redundant with the table owner.
			if strings.HasPrefix(key, "\xfe#") {
				if _, tail, ok := strings.Cut(key, "@"); ok {
					key = "\xfe" + tail
				}
			}
			// Pattern ambient modules with import attributes carry a process-global
			// NodeId suffix (`pattern@<nodeId>`) to prevent merging. Normalize that
			// compiler-specific counter to the declaration's deterministic start offset.
			if strings.HasPrefix(key, "\xfe\"") {
				if idx := strings.LastIndex(key, "\"pattern@"); idx >= 0 && len(s.Declarations()) > 0 {
					key = fmt.Sprintf("%s\"@%d", key[:idx], s.Declarations()[0].Pos())
				}
			}
			if strings.HasPrefix(key, "@") {
				key = "@" + key
			}
			key = strings.ReplaceAll(key, "\xfe", "@")
			fmt.Fprintf(out, "%s %s %q %d", nodeID(owner), kind, key, s.Flags())
			for _, d := range s.Declarations() {
				fmt.Fprint(out, " ", nodeID(d))
			}
			fmt.Fprintln(out)
		}
	}
	seen := map[*ast.Symbol]bool{}
	var visit func(*ast.Node) bool
	visit = func(n *ast.Node) bool {
		table(n, "local", n.Locals())
		if s := n.Symbol(); s != nil && !seen[s] {
			seen[s] = true
			table(n, "member", s.Members())
			table(n, "export", s.Exports())
		}
		return n.ForEachChild(visit)
	}
	visit(file.AsNode())
	for _, d := range file.BindDiagnostics() {
		fmt.Fprintf(out, "error %d %d %d\n", d.Code(), d.Pos(), d.End())
	}
}
