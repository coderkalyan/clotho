// 10.8, 10.9: an assignment pattern in a return takes its type from the return
// type; a structure returned by a call can be returned again.
module top;
  typedef struct { int a; int b; } pair_t;
  pair_t p;

  function pair_t pair(int v);
    return '{b: v, a: v + 1};
  endfunction

  function pair_t again(int v);
    return pair(v);
  endfunction

  initial begin
    p = again(5);
    $display("%0d %0d", p.a, p.b);
  end
endmodule
