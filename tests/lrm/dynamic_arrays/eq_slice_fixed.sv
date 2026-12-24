// 7.4.5, 11.2.2: a slice has a constant size, so a slice of a dynamic array is a
// fixed-size array and can be compared with one of the same size (ruling D7).
module test;
  int d[];
  int f[2];
  initial begin
    d = new[3];
    d[0] = 1;
    d[1] = 2;
    d[2] = 3;
    f[0] = 1;
    f[1] = 2;
    $display("%b %b", d[0:1] == f, d[1:2] == f);
  end
endmodule
