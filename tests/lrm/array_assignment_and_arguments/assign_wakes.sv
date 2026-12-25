module top;
  int a [4];
  int x [2];
  task automatic two(output int o [2]);
    o = '{8, 9};
  endtask
  always @(a[2]) $display("time %0d: %0d", $time, a[2]);
  initial begin
    x = '{5, 6};
    #1 a[1:2] = x;
    #1 two(a[2:3]);
    #1 a = '{1, 2, 3, 4};
    #1 $finish;
  end
endmodule
