// 13.4.1: within a hierarchical name the function name is the scope, even inside
// the function: top.f.a is the local variable, f.a the member.
module top;
  typedef struct { int a; int b; } pair_t;
  pair_t p;

  function pair_t f(int v);
    int a;
    f.a = v;
    top.f.a = 100;
    $display("local %0d", a);
    $display("member %0d", f.a);
  endfunction

  initial p = f(5);
endmodule
