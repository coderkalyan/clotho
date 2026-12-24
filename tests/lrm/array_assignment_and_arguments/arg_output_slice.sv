module top;
  int a [3:0];
  task automatic two(output int o [2]);
    o = '{8, 9};
  endtask
  initial begin
    a = '{1, 2, 3, 4};
    two(a[2:1]);
    $display("%0d %0d %0d %0d", a[3], a[2], a[1], a[0]);
    $finish;
  end
endmodule
