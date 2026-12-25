// 10.9.2, 13.4.2: evaluating an item can evaluate the same pattern again in a recursive call; the
// items already evaluated keep their values.
module top;
  typedef struct { int x; int y; } pair_t;
  pair_t s;
  function automatic int total(input pair_t p);
    return p.x + p.y;
  endfunction
  function automatic pair_t make(input int n);
    if (n == 0) return '{0, 0};
    return '{n, total(make(n - 1))};
  endfunction
  initial begin
    s = make(2);
    $display("%0d %0d", s.x, s.y);
  end
endmodule
