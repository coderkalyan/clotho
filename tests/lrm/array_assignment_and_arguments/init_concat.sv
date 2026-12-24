module top;
  int d [] = {4, 5, 3, 1};
  int f [3:0] = {4, 5, 3, 1};
  initial begin
    $display("dynamic %0d: %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3]);
    $display("fixed: %0d %0d %0d %0d", f[3], f[2], f[1], f[0]);
    $finish;
  end
endmodule
