grammar RusefiConfigGrammar;

@header {
    package com.rusefi.generated;
}

// ...be generous in line endings...
ENDL: ('\n' | '\r\n' | '\r');

LINE_COMMENT: '!' ~[\r\n]* -> skip;
LINE_COMMENT2: '//' ~[\r\n]* -> skip;
WS: [ \t]+ -> skip ;

// Special tokens need highest priority
Struct: 'struct';
StructNoPrefix: 'struct_no_prefix';
EndStruct: 'end_struct';
Definition: '#define';
Unused: 'unused';
Custom: 'custom';
Datatype: (('S'|'U')('08'|'16'|'32')) | 'F32';
Iterate: 'iterate';
Bits: 'bits';
Bit: 'bit';
Array: 'array';
Scalar: 'scalar';
Autoscale: 'autoscale';
Autotemp: 'autotemp';
NoLog: 'nolog';
Resizable: 'resizable';

ArrayDimensionSeparator: 'x';

MUL: '*';
DIV: '/';
ADD: '+';
SUB: '-';

IntegerChars: [-]?[0-9]+;
FloatChars: IntegerChars [.] ([0-9]+)?;

IdentifierChars : [a-zA-Z_]([a-zA-Z0-9_]*);

// TODO: do we need replacementIdent AND identifier to be here?
replacementIdent: integer | '@@' IdentifierChars '@@' | identifier;

String: [a-zA-Z_0-9.']+;

// match a quote, then anything not a quote, then another quote
QuotedString: '"' ~'"'* '"';

// legacy, remove me!
SemicolonedSuffix: ';' ~([;] | '\n')*;
SemicolonedString: SemicolonedSuffix ';';

integer: IntegerChars;
floatNum: FloatChars | IntegerChars;

expr
    : floatNum          # EvalNumber
    | '{' expr '}'      # EvalParens
    | expr MUL expr     # EvalMul
    | expr DIV expr     # EvalDiv
    | expr ADD expr     # EvalAdd
    | expr SUB expr     # EvalSub
    | replacementIdent  # EvalReplacement
    ;

numexpr: expr;

identifier: IdentifierChars | 'offset' | 'ArrayDimension';

restOfLine
    : ~ENDL*
    | 'true'
    | 'false';

definition
    : Definition identifier integer
    | Definition identifier floatNum
    | Definition identifier numexpr
    | Definition identifier restOfLine;
struct: (Struct | StructNoPrefix) identifier ('@brief' restOfLine)? ENDL+ statements EndStruct;

fieldOption
    : ('min' | 'max' | 'scale' | 'offset' | ) ':' numexpr
    | 'digits' ':' integer
    | ('unit' | 'comment') ':' QuotedString
    ;

fieldOptionsList
    : '(' fieldOption? (',' fieldOption)* ')'
    // TODO: why does the next line have a comma?
    | /* legacy! */ (',' | SemicolonedString) (QuotedString ',' numexpr ',' numexpr ',' numexpr ',' numexpr ',' /*digits =*/integer)?
    | /* legacy! */ SemicolonedSuffix
    ;

arrayLengthSpec: numexpr (ArrayDimensionSeparator numexpr)?;

// Keywords between a field's type and its name, in any order. Each may appear at most once (checked by
// the parser). nolog keeps an output channel out of the TS and SD datalogs while leaving it available
// to gauges and Lua.
fieldModifier: Autoscale | Autotemp | NoLog;

scalarField: identifier fieldModifier* identifier (fieldOptionsList)?;
arrayField: identifier '[' arrayLengthSpec Iterate? ']' fieldModifier* identifier SemicolonedString? (fieldOptionsList)?;
bitField: Bit NoLog? identifier (',' QuotedString ',' QuotedString)? ('(' 'comment' ':' QuotedString ')')? SemicolonedSuffix?;

unionField: 'union' ENDL+ fields 'end_union';

tableAxisSpec: ('min' numexpr 'max' numexpr|'num' numexpr);
tableMaxSize: 'maxsize' numexpr;
tableField: 'begin_table' tableMaxSize? ENDL+
    'table_rows' tableAxisSpec scalarField ENDL+
    'table_cols' tableAxisSpec scalarField  ENDL+
    ('table_values' scalarField ENDL+)+
    'end_table';

field
    : scalarField
    | arrayField
    | bitField
    | unionField
    | tableField
    ;

fields
    : (field ENDL+)+
    ;

// Indicates X bytes of free space
unusedField: Unused integer;

// the "integer '=' QuotedString" form is a compacted enum, where each name is explicitly paired
// with its numeric value instead of the name's position implying it
enumVal: integer '=' QuotedString | QuotedString | integer;

enumRhs
    : replacementIdent
    | enumVal (',' enumVal)*
    ;

enumTypedefSuffix: /*ignored*/replacementIdent Bits ',' Datatype ',' '@OFFSET@' ',' '[' integer ':' integer ']' ',' enumRhs;
scalarTypedefSuffix: /*ignored*/integer Scalar ',' Datatype ',' '@OFFSET@' fieldOptionsList;
stringTypedefSuffix: /*ignored*/replacementIdent 'string' ',' 'ASCII' ',' '@OFFSET@' ',' numexpr;

typedef: Custom identifier (enumTypedefSuffix | scalarTypedefSuffix | stringTypedefSuffix);

// Root statement is allowed to appear in the root of the file
rootStatement
    : definition
    | struct
    | typedef
    // TODO: remove me, and build multi-lambda-table in to the language
    | ('#if' | '#else' | '#endif') restOfLine
    | // empty line counts as a statement
    ;

rootStatements
    : (rootStatement ENDL+)* rootStatement
    ;

// Statements are allowed to appear inside a struct
statement
    : rootStatement
    | field /* tolerate trailing semicolon */ (';')?
    | unusedField
    ;

statements
    : (statement ENDL+)+
    ;

content: rootStatements EOF;
