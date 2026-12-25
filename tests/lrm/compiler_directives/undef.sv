// `undef leaves the macro as if it had never been defined, and only that macro
// (22.5.2). It can be defined again. The name of a macro with arguments is
// given without them.
`define KEPT 1
`define A 2
`define F(x) (x + 1)
`undef A
`undef F
module t;
  initial begin
`ifdef A
    $display("A defined");
`endif
`ifdef F
    $display("F defined");
`endif
    $display("%0d", `KEPT);
`define A 3
    $display("%0d", `A);
  end
endmodule
