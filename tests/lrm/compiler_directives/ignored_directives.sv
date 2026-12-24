// Directives in an ignored block are not processed (22.2, 22.6). `resetall would
// also be illegal in a module.
`define KEPT 1
module t;
  initial begin
`ifdef NONE
`define EXTRA
`undef KEPT
`resetall
`line 900 "orig.v" 0
`endif
`ifdef EXTRA
    $display("EXTRA defined");
`endif
`ifdef KEPT
    $display("KEPT defined");
`endif
    $display("%0d", `__LINE__);
  end
endmodule
