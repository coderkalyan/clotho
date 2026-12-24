// 8.24: a default argument value of the prototype applies whether the out-of-block
// declaration omits it or repeats it. It is evaluated in the scope of the class.
int base = 1000;

class C;
  static int base = 40;
  extern function int f(int a, int b = base + 2);
  extern function int g(int a = 5);
endclass

function int C::f(int a, int b);
  return a + b;
endfunction

function int C::g(int a = 5);
  return a * 2;
endfunction

module t;
  C c = new;
  initial begin
    $display("omitted %0d", c.f(1));
    $display("overridden %0d", c.f(1, 2));
    C::base = 50;
    $display("evaluated again %0d", c.f(1));
    $display("repeated %0d", c.g());
  end
endmodule
