// 14.15: posedge and negedge of a clocking input are edges of the sampled value.
module t;
  bit clk;
  logic d = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
  initial repeat (8) #5 clk = !clk;
  initial begin
    #7 d = 1;
    #10 d = 0;
  end
  initial begin
    @(cb);
    #1 @(posedge cb.d);
    $display("posedge %0d", $time);
    @(negedge cb.d);
    $display("negedge %0d", $time);
  end
endmodule
