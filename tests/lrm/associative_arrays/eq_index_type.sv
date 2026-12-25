// 11.2.2, 6.22.2: compared arrays need equivalent types, index types included.
module top;
  int a[int], b[int], c[byte];
  initial begin
    a[1] = 1;
    b[1] = 1;
    $display("%0d", a == c);
  end
endmodule
