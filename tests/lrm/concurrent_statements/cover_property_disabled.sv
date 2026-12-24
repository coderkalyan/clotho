// 16.14.3: a disabled evaluation is not a success and does not execute the pass statement.
module top;
  bit clk, rst, a;

  task tick(bit vrst, bit va);
    rst = vrst; a = va;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  cover property (@(posedge clk) disable iff (rst) a) $display("%0d covered", $time);

  initial begin
    tick(0, 1);
    tick(1, 1);
    tick(0, 1);
  end
endmodule
