// An ignored block shall still follow the lexical conventions (22.6). A string
// literal shall end on its line (5.9).
module t;
`ifdef NONE
  initial $display("open);
`endif
endmodule
