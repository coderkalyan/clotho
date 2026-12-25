// 35.5.6, 35.6.1, H.7.6: a fixed-size array is passed with its lowest index first. memset
// clears two elements of four. size_t is taken as 64 bits wide.
module t;
  import "DPI-C" function chandle memset(inout int d [0:3], input int c, input longint unsigned n);
  int a [0:3];
  initial begin
    foreach (a[i]) a[i] = i + 1;
    void'(memset(a, 0, 8));
    $display("%0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
  end
endmodule
