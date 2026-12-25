module top;
  parameter N = 2;
  int a [3] = '{10, 20, 30};
  int r [2:0] = '{10, 20, 30};
  int p [N + 1] = '{40, 50, 60};
  initial begin
    $display("%0d %0d %0d", a[0], a[1], a[2]);
    $display("%0d %0d %0d", r[0], r[1], r[2]);
    $display("%0d %0d %0d", p[0], p[1], p[2]);
  end
endmodule
