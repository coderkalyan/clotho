// 13.5.3: a default argument is evaluated in the scope of the subroutine's declaration, so the
// default of an output or inout names a member of the object the method is called on.
class C;
  int m = 1;
  logic [3:0] hi, lo;
  function void f(output int o = m); o = 77; endfunction
  function void g(inout int o = m); o = o + 100; endfunction
  function void h(output logic [7:0] o = {hi, lo}); o = 8'hab; endfunction
endclass
class E extends C;
  C c = new;
  function void go();
    c.f();
    $display("%0d %0d", m, c.m);
    c.g();
    $display("%0d %0d", m, c.m);
    hi = 0;
    lo = 0;
    c.h();
    $display("%h%h %h%h", hi, lo, c.hi, c.lo);
  endfunction
endclass
module t;
  E e;
  C c;
  initial begin
    e = new;
    e.go();
    c = new;
    c.f();
    $display("%0d", c.m);
  end
endmodule
