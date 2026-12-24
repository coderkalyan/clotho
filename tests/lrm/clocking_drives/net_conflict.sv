// 14.16.2: a driven value is resolved with the net's other drivers. Against a
// continuous assignment of the same strength the result is x.
module t;
  bit clk;
  wire w;
  assign w = 0;
  clocking cb @(posedge clk);
    output w;
  endclocking
  initial #5 clk = 1;
  initial begin
    @(cb);
    cb.w <= 1;
    #1 $display("w=%b", w);
  end
endmodule
