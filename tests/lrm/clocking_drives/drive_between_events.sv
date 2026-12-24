// 14.16: a drive executed between clocking events evaluates its right-hand side
// at once, does not block, and takes effect at the next clocking event.
module t;
  bit clk;
  int v, r = 1;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial repeat (6) #5 clk = !clk;
  always @(v) $display("%0d v=%0d", $time, v);
  initial begin
    #7 cb.v <= r;
    $display("%0d executed", $time);
    #1 r = 2;
  end
endmodule
