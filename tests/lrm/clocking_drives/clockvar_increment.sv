// 14.16: a clockvar is not written by an increment. It is an inout, so reading it
// is legal.
module t;
  bit clk;
  int v;
  clocking cb @(posedge clk);
    inout v;
  endclocking
  initial begin
    cb.v++;
  end
endmodule
