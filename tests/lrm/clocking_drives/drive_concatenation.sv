// 14.16: the target of a synchronous drive is not a concatenation.
module t;
  bit clk, a, b;
  clocking cb @(posedge clk);
    output a, b;
  endclocking
  initial begin
    {cb.a, cb.b} <= 2'b10;
  end
endmodule
