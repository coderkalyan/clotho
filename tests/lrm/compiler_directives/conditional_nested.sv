// The directives of an inner conditional apply only to it, also when the outer
// block is ignored (22.6).
`define A
module t;
  initial begin
`ifdef NONE
    $display("1 outer");
  `ifdef A
    $display("1 inner A");
  `else
    $display("1 inner else");
  `endif
    $display("1 outer end");
`else
    $display("1 outer else");
`endif
`ifdef A
  `ifdef NONE
    $display("2 inner NONE");
  `elsif A
    $display("2 inner A");
  `endif
    $display("2 outer end");
`else
    $display("2 outer else");
`endif
  end
endmodule
