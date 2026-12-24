// A language element may precede a directive on the same line (22.2).
`define A 1
module t;
  int v; `define B 2
  initial begin
    v = `A; `undef A
`ifdef A
    $display("A defined");
`endif
    $display("%0d %0d", v, `B);
  end
endmodule
