// 6.21, 6.8: the variables of an automatic function without an initializer start
// each call at the default value of their type.
module top;
  typedef struct { int i; real r; } pair_t;

  function automatic void f();
    logic [3:0] l;
    pair_t p;
    string s;
    int q[$];
    $display("%b %0d %.1f [%s] %0d", l, p.i, p.r, s, q.size());
    l = 4'd1;
    p.i = 2;
    p.r = 3.5;
    s = "old";
    q.push_back(4);
  endfunction

  initial begin
    f();
    f();
  end
endmodule
