// Split the same files as TypeScript's own runner and emit syntax + file-local binder traces.
package main

import (
	"encoding/json"
	"fmt"
	"os"
	"strings"

	"github.com/microsoft/TypeScript/tsc/internal/ast"
	"github.com/microsoft/TypeScript/tsc/internal/core"
	"github.com/microsoft/TypeScript/tsc/internal/parser"
	"github.com/microsoft/TypeScript/tsc/internal/testrunner"
	"github.com/microsoft/TypeScript/tsc/internal/tspath"
)

type virtualFile struct {
	Name     string `json:"name"`
	Source   string `json:"source"`
	Syntax   string `json:"syntax"`
	Bindings string `json:"bindings"`
	Excluded bool   `json:"excluded,omitempty"`
}
type testCase struct {
	Path      string            `json:"path"`
	Files     []virtualFile     `json:"files"`
	Symlinks  map[string]string `json:"symlinks,omitempty"`
	Directory string            `json:"directory,omitempty"`
	Options   map[string]string `json:"options,omitempty"`
	Error     string            `json:"error,omitempty"`
}

func inspect(input [2]string, splitOnly bool) (result testCase) {
	result.Path = input[0]
	defer func() {
		if caught := recover(); caught != nil {
			result.Error = fmt.Sprint(caught)
		}
	}()
	files, links, dir, options, err := testrunner.ParseTestFilesAndSymlinks(
		strings.TrimPrefix(input[1], "\ufeff"), input[0],
		func(name, content string, opts map[string]string) (virtualFile, error) {
			return virtualFile{Name: name, Source: content}, nil
		})
	if err != nil {
		result.Error = err.Error()
		return
	}
	result.Files, result.Symlinks, result.Directory, result.Options = files, links, dir, options
	if dir == "" {
		dir = "/src"
	}
	for i := range files {
		unit := &files[i]
		path := tspath.ToRootedFilePath(unit.Name, tspath.ToRootedDirectoryPath(dir, "/src"))
		kind := core.GetScriptKindFromFileName(path)
		switch kind {
		case core.ScriptKindTS, core.ScriptKindTSX, core.ScriptKindJS, core.ScriptKindJSX:
		default:
			unit.Excluded = true
			continue
		}
		if splitOnly {
			continue
		}
		tree := parser.ParseSourceFile(ast.SourceFileParseOptions{FileName: path, PathKey: tspath.PathKey(path)}, unit.Source, kind)
		var syntax, bindings strings.Builder
		writeSyntax(tree, &syntax)
		writeBindings(tree, &bindings)
		unit.Syntax, unit.Bindings = syntax.String(), bindings.String()
	}
	return
}

func main() {
	var input [][2]string
	if err := json.NewDecoder(os.Stdin).Decode(&input); err != nil {
		panic(err)
	}
	output := json.NewEncoder(os.Stdout)
	output.SetEscapeHTML(false)
	splitOnly := len(os.Args) == 2 && os.Args[1] == "--split"
	for _, item := range input {
		if err := output.Encode(inspect(item, splitOnly)); err != nil {
			panic(err)
		}
	}
}
