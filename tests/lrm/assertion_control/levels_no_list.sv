// 20.11: without a scope list, levels count from the top-level modules, wherever the task is called:
// levels 1 leaves out every instance, the calling one included.
module sub(input logic clk);
  bit ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;

  task off_one_level;
    $assertoff(1);
  endtask
endmodule

module top;
  bit clk, ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;

  sub u1(clk);
  sub u2(clk);

  initial begin
    u1.off_one_level;
    #5 clk = 1;
    #5 $display("top %0d, u1 %0d, u2 %0d", ran, u1.ran, u2.ran);
  end
endmodule
