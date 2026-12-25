module top;
  int a [2];
  task automatic three(output int o []);
    o = '{7, 8, 9};
  endtask
  initial begin
    a = '{1, 2};
    three(a);
    $display("%0d %0d", a[0], a[1]);
    $finish;
  end
endmodule
