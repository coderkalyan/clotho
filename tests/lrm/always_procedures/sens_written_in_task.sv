// 9.2.2.2.1: only a write in the block or in a function it calls takes a variable off the
// list. A write in a task it calls does not.
module top;
  int a, b, y;

  task set_a;
    a = 1;
  endtask

  always_comb begin
    y = a;
    if (b != 0) set_a();
  end

  initial begin
    #1 a = 5;
    #1 $display("y=%0d", y);
  end
endmodule
