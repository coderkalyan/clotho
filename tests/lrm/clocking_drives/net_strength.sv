// 14.16: the driver has strength (strong1, strong0), so it overrides a pull.
module t;
  bit clk;
  wire w;
  assign (pull1, pull0) w = 0;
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
