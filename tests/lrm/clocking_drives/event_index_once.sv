// 14.15: a dynamic index in the @ expression is evaluated once, when the @
// executes. The process keeps waiting for bit 0 although i becomes 1.
module t;
  bit clk;
  logic [1:0] d = 2'b11;
  int i = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
  initial repeat (8) #5 clk = !clk;
  initial begin
    #8 i = 1;
    #4 d[1] = 0;
    #10 d[0] = 0;
  end
  initial begin
    @(cb);
    #1 @(negedge cb.d[i]);
    $display("%0d", $time);
  end
endmodule
