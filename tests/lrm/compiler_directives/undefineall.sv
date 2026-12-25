// `undefineall undefines every macro defined before it, and may appear inside a
// design element (22.5.3).
`define A 1
`define F(x) (x + 1)
module t;
`define B 2
  initial begin
`undefineall
`ifdef A
    $display("A defined");
`endif
`ifdef F
    $display("F defined");
`endif
`ifdef B
    $display("B defined");
`endif
`define A 3
    $display("%0d", `A);
  end
endmodule
