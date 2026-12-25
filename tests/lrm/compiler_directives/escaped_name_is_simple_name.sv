// The backslash is not part of an identifier (5.6.1), so an escaped macro name
// and the same simple name are one macro (22.5.1).
`define \one 1
`define two 2
module t;
  initial $display("%0d %0d", `one, `\two );
endmodule
