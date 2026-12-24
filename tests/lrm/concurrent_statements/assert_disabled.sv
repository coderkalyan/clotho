// 16.14.1: a disabled evaluation executes neither the pass nor the fail statement.
module top;
  bit clk, rst, a;

  task tick(bit vrst, bit va);
    rst = vrst; a = va;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assert property (@(posedge clk) disable iff (rst) a)
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);

  initial begin
    tick(0, 1);
    tick(1, 1);
    tick(1, 0);
    tick(0, 0);
  end
endmodule
