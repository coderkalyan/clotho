// `__FILE__ is a compiler directive (22.1), so it shall not be in the middle of an
// `include directive (22.2). The file would include itself only once.
`ifndef AGAIN
`define AGAIN
`include `__FILE__
module t;
endmodule
`endif
