module top;
  int x = 1;
  int y = 1;
  task automatic work(ref int a, int b);
    b = 2;
    #5;
  endtask
  initial work(x, y);
  initial #2 $display("y=%0d", y);
endmodule
