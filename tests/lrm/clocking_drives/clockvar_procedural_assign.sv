// 14.16: a clockvar is not written by a procedural continuous assignment.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial begin
    assign cb.v = 1;
  end
endmodule
