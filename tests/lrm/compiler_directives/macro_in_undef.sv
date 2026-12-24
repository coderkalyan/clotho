// Macros are expanded within a compiler directive (22.2): `undef `WHICH
// undefines FEATURE, not WHICH.
`define WHICH FEATURE
`define FEATURE
`undef `WHICH
module t;
  initial begin
`ifdef FEATURE
    $display("FEATURE defined");
`else
    $display("FEATURE not defined");
`endif
`ifdef WHICH
    $display("WHICH defined");
`else
    $display("WHICH not defined");
`endif
  end
endmodule
