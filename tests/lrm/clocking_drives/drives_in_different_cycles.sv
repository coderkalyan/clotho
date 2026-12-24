// 14.16.2: drives that mature in different cycles all take effect, each in its
// own cycle, whatever the order in which they were executed.
module t;
  bit clk;
  int v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial repeat (8) #5 clk = !clk;
  always @(v) $display("%0d v=%0d", $time, v);
  initial begin
    @(cb);
    cb.v <= ##3 3;
    cb.v <= ##1 1;
    cb.v <= ##2 2;
  end
endmodule
