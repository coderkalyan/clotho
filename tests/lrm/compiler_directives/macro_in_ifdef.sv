// Macros are expanded within a compiler directive (22.2): `ifdef `WHICH asks
// whether FEATURE is defined, not whether WHICH is.
`define WHICH FEATURE
module t;
  initial begin
`ifdef `WHICH
    $display("1 defined");
`else
    $display("1 not defined");
`endif
`define FEATURE
`ifdef `WHICH
    $display("2 defined");
`else
    $display("2 not defined");
`endif
  end
endmodule
