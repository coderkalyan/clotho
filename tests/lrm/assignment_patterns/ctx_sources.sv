// 10.8: each of these is an expression of an unpacked array or structure type, so each is a legal
// source. 7.4.5: a slice of an array. 10.10: unpacked array concatenation, whose items are elements
// or arrays of them. 11.11: min:typ:max. 11.4.11: the conditional operator. 11.3.6: an assignment in
// an expression has the value of its left-hand side.
module top;
  typedef struct { int a; int b; } s_t;
  int big [4] = '{0, 1, 2, 3};
  int from_slice [2] = big[1:2];
  int r [2];
  int c [3];
  int d [2][2];
  s_t v0 = '{1, 2}, v1 = '{8, 9}, w, n [2];
  struct { s_t m; int k; } pm;
  bit sel = 1;
  int e [2];

  function automatic void show(input s_t x);
    $display("argument: %0d %0d", x.a, x.b);
  endfunction

  initial begin
    $display("slice initializer: %0d %0d", from_slice[0], from_slice[1]);
    r = {1, 2};
    $display("concatenation: %0d %0d", r[0], r[1]);
    c = {9, r};
    $display("array item: %0d %0d %0d", c[0], c[1], c[2]);
    d = {r, big[2:3]};
    $display("array elements: %0d %0d %0d %0d", d[0][0], d[0][1], d[1][0], d[1][1]);
    e = (r : r : r);
    $display("mintypmax: %0d %0d", e[0], e[1]);
    pm = '{sel ? v0 : v1, 5};
    $display("conditional member: %0d %0d %0d", pm.m.a, pm.m.b, pm.k);
    n = '{v1, sel ? v1 : v0};
    $display("elements: %0d %0d", n[0].a, n[1].b);
    show((w = v1));
    $display("assigned: %0d %0d", w.a, w.b);
    pm = '{(w = v0), 6};
    $display("assignment member: %0d %0d %0d %0d", pm.m.a, pm.m.b, w.a, w.b);
  end
endmodule
