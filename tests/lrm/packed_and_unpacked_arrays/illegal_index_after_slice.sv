module top;
  int a [0:3] = '{1, 2, 3, 4};
  int x;
  initial begin
    x = a[1:2][1];
    $display("%0d", x);
  end
endmodule
