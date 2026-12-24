// 20.11: without a scope list, the task controls the whole design, wherever it is called.
module sub(input logic clk);
  bit ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;

  task all_off;
    $assertoff;
  endtask

  task all_on;
    $asserton(0);
  endtask
endmodule

module top;
  bit clk, ran;

  a1: assert property (@(posedge clk) 1'b1) ran = 1;

  sub u1(clk);
  sub u2(clk);

  task tick;
    ran = 0;
    u1.ran = 0;
    u2.ran = 0;
    #5 clk = 1;
    #5 clk = 0;
    $display("top %0d, u1 %0d, u2 %0d", ran, u1.ran, u2.ran);
  endtask

  initial begin
    u1.all_off;
    tick;
    u1.all_on;
    tick;
  end
endmodule
