// 13.4.1: a member can be selected from a call that returns a structure.
module top;
  typedef struct { int a; int b; } pair_t;

  function pair_t f(int v);
    f.a = v;
    f.b = v + 1;
  endfunction

  initial $display("%0d", f(5).b);
endmodule
