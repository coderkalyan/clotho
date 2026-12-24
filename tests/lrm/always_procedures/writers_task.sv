// 9.2.2.2: a variable assigned within a task that always_comb calls may be
// assigned by other processes.
module top;
  int a, y;

  task set(int x);
    y = x;
  endtask

  always_comb set(a);

  initial begin
    #1 y = 50;
    #1 $display("initial: y=%0d", y);
    a = 3;
    #1 $display("always_comb: y=%0d", y);
  end
endmodule
