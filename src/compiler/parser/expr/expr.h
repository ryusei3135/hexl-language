#pragma once

#include "node.h"
#include "parse.h"

NodeIdx parse_expr_add(struct Parser* self);

// scope.c
enum ParserErrs parse_scope_expr(struct Parser* self);