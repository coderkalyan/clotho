// The parentheses of a query with no argument are optional (LRM 13.5.5), so `a.s.constraint_mode`,
// `super.s.constraint_mode` and `A::s.constraint_mode` name the same block as their parenthesized
// forms. X has a non-static block `s` of its own, which the scoped query must not read (LRM 8.15,
// 8.23, 18.9). After `A::s` is turned off, its static block reads 0; D's block `s` is on.
class A;
  rand bit [7:0] x;
  static constraint s { x == 1; }
endclass

class D extends A;
  static constraint s { x == 2; }
  function void show();
    $display("%0d %0d %0d %0d", super.s.constraint_mode, super.s.constraint_mode(),
             s.constraint_mode, s.constraint_mode());
  endfunction
endclass

class X;
  rand bit [7:0] x;
  constraint s { x == 3; }
  function void show();
    $display("%0d %0d", A::s.constraint_mode, A::s.constraint_mode());
  endfunction
endclass

module top;
  A a;
  D d;
  X x;
  initial begin
    a = new;
    d = new;
    x = new;
    A::s.constraint_mode(0);
    $display("%0d %0d", a.s.constraint_mode, a.s.constraint_mode());
    $display("%0d %0d", d.s.constraint_mode, d.s.constraint_mode());
    x.show();
    d.show();
    $finish;
  end
endmodule
