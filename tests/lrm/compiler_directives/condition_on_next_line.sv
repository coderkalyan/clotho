// `ifdef needs only a token separator before its condition (22.6), and a newline
// is one (5.2).
`define A
module t;
  initial begin
`ifdef
  A
    $display("1 defined");
`else
    $display("1 not defined");
`endif
`ifdef
  (A && NONE)
    $display("2 defined");
`else
    $display("2 not defined");
`endif
  end
endmodule
