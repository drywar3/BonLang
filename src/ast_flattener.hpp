#pragma once

// A Module for canonicalizing ast nodes.
//
// - For instance, replacing constant references with the values they reference.
// ```
//  FOO :: 100;
//  x := FOO;
// ```
// would be flattened to
// ```
//  x := 100;
// ```
//
// - Expanding function calls to contain all required arguments.
//   + This involves.
//   + Filling holes left for default parameters.
//   + Replacing call to generic symbols, with calls to materialized specializations.
struct Ast_Flattner {
    // TODO
};
