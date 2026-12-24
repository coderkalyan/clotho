// 11.4.11, Table 7-1: with an ambiguous condition, a structure member declared with
// an initial value takes that value when the arms differ.
module t;
  typedef struct {
    int a = 7;
    int b;
  } s_t;
  logic cx = 1'bx;
  s_t p, q, r;
  initial begin
    p.a = 1; p.b = 2;
    q.a = 1; q.b = 3;
    r = cx ? p : q;
    $display("%0d %0d", r.a, r.b);
  end
endmodule
