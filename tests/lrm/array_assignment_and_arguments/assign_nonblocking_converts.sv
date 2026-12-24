module top;
  int f [2:1];
  int d [];
  initial begin
    f = '{1, 2};
    d <= f;
    f[2] = 9;
    $display("before: %0d", d.size());
    #1 $display("after %0d: %0d %0d", d.size(), d[0], d[1]);
    $finish;
  end
endmodule
