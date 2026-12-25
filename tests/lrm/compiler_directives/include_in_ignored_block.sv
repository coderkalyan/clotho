// An `include in an ignored block is not processed (22.2, 22.6), so the file need
// not exist.
module t;
`ifdef NEVER
`include "no_such_file.vh"
`endif
  initial $display("done");
endmodule
