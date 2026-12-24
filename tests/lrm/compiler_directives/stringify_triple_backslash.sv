// Of three backslashes before a newline between two `""", only the third is
// omitted (22.5.1). The other two are an escaped backslash (5.9.1).
`define LINES `"""one\\\
two`"""
module t;
  initial $display(`LINES);
endmodule
