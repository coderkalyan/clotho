// 9.2.2.2.1: the arguments of a task call are in the list, the contents of the
// task are not.
module top;
  int a, b, y;

  task add(int x);
    y = x + b;
  endtask

  always_comb add(a);

  initial begin
    #1 b = 5;
    #1 $display("b changed: y=%0d", y);
    a = 1;
    #1 $display("a changed: y=%0d", y);
  end
endmodule
