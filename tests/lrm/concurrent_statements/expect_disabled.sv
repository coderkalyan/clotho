// 16.17, 16.12: a disabled evaluation unblocks an expect in the time step of the disable, without an
// action or a default $error. A condition that is true only before the first tick has no effect.
module top;
  bit clk, rst, a, b;

  initial begin
    expect (@(posedge clk) disable iff (rst) a ##[1:$] b)
      $display("%0d pass", $time);
    else
      $display("%0d fail", $time);
    $display("%0d after an expect with actions", $time);
    expect (@(posedge clk) disable iff (rst) a ##[1:$] b);
    $display("%0d after an expect without actions", $time);
  end

  initial begin
    a = 1;
    #1 rst = 1;  // before the first tick
    #2 rst = 0;
    #2 clk = 1;
    #2 rst = 1;  // at 7: disables the first; before the first tick of the second
    #1 rst = 0;
    #2 clk = 0;
    #5 clk = 1;
    #2 rst = 1;  // at 17: disables the second
    #1 rst = 0;
    #2 clk = 0;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
