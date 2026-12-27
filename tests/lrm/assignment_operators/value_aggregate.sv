// 11.3.6: an assignment in an expression has the value that was assigned, cast to the type of its
// left-hand side. 7.4.5: a write with an invalid index is not performed; the value is the same.
module top;
  typedef struct { int a; int b; } s_t;
  s_t arr [2], b, v0 = '{1, 2}, v1 = '{8, 9}, w;
  struct { s_t m; int k; } pm;
  int im [2][2], ib [2], ic [2] = '{3, 4};
  int i = 9;

  function automatic void show(input s_t x);
    $display("argument: %0d %0d", x.a, x.b);
  endfunction

  initial begin
    b = (arr[i] = '{1, 2});
    $display("dropped structure: %0d %0d", b.a, b.b);
    ib = (im[i] = ic);
    $display("dropped array: %0d %0d", ib[0], ib[1]);
    b = (arr[i] = i == 9 ? v1 : v0);
    $display("dropped conditional: %0d %0d", b.a, b.b);
    b = (arr[0] = v1);
    $display("written: %0d %0d %0d %0d", b.a, b.b, arr[0].a, arr[0].b);
    show((w = v1));
    $display("assigned: %0d %0d", w.a, w.b);
    pm = '{(w = v0), 6};
    $display("member: %0d %0d %0d %0d", pm.m.a, pm.m.b, w.a, w.b);
  end
endmodule
