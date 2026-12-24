// 14.15: @ on a clocking input waits for a change of the sampled value. The pulse
// between two clocking events is never sampled; the later change is seen at the
// clocking event that samples it.
module t;
  bit clk;
  logic d = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
  initial repeat (8) #5 clk = !clk;
  initial begin
    #7 d = 1;
    #2 d = 0;
    #8 d = 1;
  end
  initial begin
    @(cb);
    #1 @(cb.d);
    $display("%0d d=%b", $time, cb.d);
  end
endmodule
