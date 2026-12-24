// 7.8.1: a wildcard index containing x or z is invalid, so it names no entry.
module top;
  int a[*];
  logic [3:0] k;
  initial begin
    a[0] = 1;
    a[2] = 2;
    k = 4'b00x0;
    $display("x exists %0d", a.exists(k));
    a.delete(k);
    $display("num %0d", a.num());
    k = 4'b00z0;
    $display("z exists %0d", a.exists(k));
  end
endmodule
