// 10.8: each expression of an assignment pattern converts to the type of its
// field or element.
module top;
  typedef struct {
    real      r;
    int       i;
    bit [3:0] b;
  } rec_t;
  rec_t s;
  int   a [2];
  initial begin
    s = '{7, 4'shf, 4'b1x0z};
    a = '{2.5, -1.5};
    $display("struct %.2f %0d %b", s.r / 2, s.i, s.b);
    $display("array %0d %0d", a[0], a[1]);
  end
endmodule
