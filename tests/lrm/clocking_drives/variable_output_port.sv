// 14.16.2, 4.9.6: an output port writes the connected variable by an implicit
// continuous assignment, so the variable cannot be a clocking output.
module source(output logic q);
  assign q = 1;
endmodule

module t;
  bit clk;
  logic v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  source s(v);
endmodule
