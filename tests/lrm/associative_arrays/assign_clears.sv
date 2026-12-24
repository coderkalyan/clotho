// 7.9.9: assignment clears the target's entries before copying the source's. The
// source is evaluated first (4.9.3), so assigning an array to itself keeps it.
module top;
  int a[int], b[int];
  initial begin
    a[1] = 10;
    a[2] = 20;
    b[2] = 200;
    b[3] = 300;
    a = b;
    $display("num %0d exists %0d", a.num(), a.exists(1));
    $display("values %0d %0d", a[2], a[3]);
    a = a;
    $display("self num %0d exists %0d %0d", a.num(), a.exists(2), a.exists(3));
  end
endmodule
