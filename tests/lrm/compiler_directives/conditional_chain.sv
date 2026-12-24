// Of an `ifdef chain only the first block whose condition succeeds is processed
// (22.6). A macro defined in that block does not enable a later one.
`define A
`define B
module t;
  initial begin
`ifdef NONE
    $display("1 NONE");
`elsif A
    $display("1 A");
`define LATE
`elsif B
    $display("1 B");
`elsif LATE
    $display("1 LATE");
`else
    $display("1 else");
`endif
`ifndef A
    $display("2 not A");
`elsif NONE
    $display("2 NONE");
`else
    $display("2 else");
`endif
`ifndef NONE
    $display("3 not NONE");
`elsif B
    $display("3 B");
`endif
  end
endmodule
