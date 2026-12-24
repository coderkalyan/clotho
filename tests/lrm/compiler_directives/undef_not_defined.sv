// `undef of a macro that was never defined is legal. A tool can issue a
// warning (22.5.2).
`undef NEVER
module t;
  initial $display("done");
endmodule
