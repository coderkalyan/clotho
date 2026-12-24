// 7.8.1, 7.8.6: a write to a wildcard array with an x or z index is ignored, with
// a warning.
module top;
  int a[*];
  logic [3:0] k;
  initial begin
    a[0] = 10;
    a[2] = 20;
    k = 4'b00x0;
    a[k] = 99;
    $display("= num %0d values %0d %0d", a.num(), a[0], a[2]);
    a[k]++;
    $display("++ num %0d values %0d %0d", a.num(), a[0], a[2]);
    a[4'b00z0] = 99;
    $display("literal num %0d values %0d %0d", a.num(), a[0], a[2]);
  end
endmodule
