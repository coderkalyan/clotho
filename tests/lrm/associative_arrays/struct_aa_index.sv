// 7.8.5: the LRM's index type, a struct holding an associative array. Indices
// compare by contents, and an entry keeps the index it was written with.
module top;
  typedef struct {
    byte B;
    int I[*];
  } unpkt_t;
  int a[unpkt_t];
  unpkt_t k1, k2;
  initial begin
    k1.B = 1;
    k1.I[3] = 30;
    k1.I[4] = 40;
    a[k1] = 5;
    k2.B = 1;
    k2.I[4] = 40;
    k2.I[3] = 30;
    $display("equal contents %0d", a.exists(k2));
    k1.I[9] = 90;
    $display("changed variable %0d", a.exists(k1));
    $display("original index %0d", a.exists(k2));
  end
endmodule
