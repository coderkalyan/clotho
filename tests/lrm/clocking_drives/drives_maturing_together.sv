// 14.16.2: of two drives that mature in one cycle, the one executed last is the
// only one made, also when they were executed in different cycles. Both mature at
// 25; the last one drives the value v already has, so v does not change.
module t;
  bit clk, v;
  default clocking cb @(posedge clk);
    output v;
  endclocking
  initial repeat (8) #5 clk = !clk;
  always @(v) $display("%0d v=%b", $time, v);
  initial begin
    ##1;
    cb.v <= 1;
    cb.v <= ##2 0;
    ##1 cb.v <= ##1 1;
    #20 $display("%0d v=%b at the end", $time, v);
  end
endmodule
