// 16.6: outside procedural code an assertion shall not reference an automatic variable.
module top;
  bit clk;

  initial begin : stim
    automatic bit v;
    v = 1;
  end

  cover property (@(posedge clk) stim.v);
endmodule
