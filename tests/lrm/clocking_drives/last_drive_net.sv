// 14.16.2: of two drives in one time step only the last value is driven onto the
// net. The net has that value from the cycle before, so it does not change.
module t;
  bit clk;
  wire w;
  clocking cb @(posedge clk);
    output w;
  endclocking
  initial repeat (4) #5 clk = !clk;
  initial #7 forever @(w) $display("change to %b", w);
  initial begin
    @(cb);
    cb.w <= 0;
    @(cb);
    cb.w <= 1;
    cb.w <= 0;
    #1 $display("w=%b", w);
  end
endmodule
