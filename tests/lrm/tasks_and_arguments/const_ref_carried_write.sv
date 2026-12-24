module top;
  int x = 1;
  int y = 1;
  task automatic watch(const ref int a, int b);
    int n;
    #5 b = n;
    $display("n=%0d", n);
  endtask
  initial watch(x, y);
  initial #2 y = 2;
endmodule
