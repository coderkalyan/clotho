// An `else in a macro definition is hidden and does not end an ignored block
// (22.6), also on a continued line of the definition.
module t;
  initial begin
`ifdef NONE
`define M `else
    $display("wrong 1");
`define N 1 \
  `else
    $display("wrong 2");
`endif
    $display("done");
  end
endmodule
