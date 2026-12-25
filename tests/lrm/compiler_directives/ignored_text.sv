// An ignored block needs only to follow the lexical conventions (22.6): it need
// not parse, and may use macros that are not defined.
module t;
`ifdef NONE
  ) module = [ 4'hf ; end end
  `NOT_DEFINED(1, 2)
  some words "and a string" endmodule
`endif
  initial $display("done");
endmodule
