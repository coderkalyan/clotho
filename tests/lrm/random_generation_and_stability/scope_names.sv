// In a std::randomize constraint block a name is a random variable only where the code itself
// shows that it is an argument, or an element of one, hierarchically too. Every other name is
// a state variable (18.12.1, docs/lrm/995.md).
module top;
  int a[3];
  int aa[int][int];
  int k, ok, v;
  int b[2];

  function automatic void by_ref(ref int x, ref int y);
    ok = std::randomize(x) with { x == y + 1; };
  endfunction

  initial begin
    a = '{5, 6, 7};
    k = 2;
    ok = std::randomize(a[1]) with { a[1] == a[k] + 1; };
    $display("state element %0d %0d %0d %0d", ok, a[0], a[1], a[2]);
    k = 1;
    ok = std::randomize(a[k]) with { a[k] == 3; };
    $display("computed index %0d %0d", ok, a[1]);
    ok = std::randomize(v, v) with { v == 9; };
    $display("twice %0d %0d", ok, v);
    ok = std::randomize(b, b[1]) with { b[0] == 2; b[1] == b[0] + 2; };
    $display("element of an argument %0d %0d %0d", ok, b[0], b[1]);
    aa[1][2] = 0;
    k = 2;
    ok = std::randomize(aa[1][k]) with { aa[1][k] == 8; };
    $display("associative %0d %0d", ok, aa[1][2]);
    v = 4;
    by_ref(v, k);
    $display("references %0d %0d", ok, v);
  end
endmodule
