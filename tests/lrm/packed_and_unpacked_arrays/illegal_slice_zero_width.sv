module top;
  int a [0:3] = '{1, 2, 3, 4};
  int b [0:3] = '{1, 2, 3, 4};
  initial begin
    $display("%b", a[1 +: 0] == b[1 +: 0]);
  end
endmodule
