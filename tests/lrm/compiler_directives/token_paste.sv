// `` separates tokens of the macro text without adding white space, so that an
// argument can become part of an identifier (22.5.1).
`define append(f) f``_primary
`define JOIN(a, b) a``b
module t;
  int clock_primary = 4;
  initial $display("%0d %0d", `append(clock), `JOIN(clock,_primary));
endmodule
