// 8.25.1: in an out-of-block declaration of a parameterized class, C:: implies no
// specialization, so the body serves each one with its own parameters and statics.
class C #(int p = 1, type T = int);
  static int calls = 0;
  T v;
  extern static function T f();
  extern function new(T x);
endclass

function C::T C::f();
  calls++;
  return p + C::p;
endfunction

function C::new(T x);
  v = x;
endfunction

module t;
  C#(1, byte) o = new(8'hFF);
  initial begin
    $display("%0d", C#()::f());
    $display("%0d", C#(5)::f());
    $display("%0d", C#(5)::f());
    $display("%0d", C#(100, byte)::f());
    $display("calls %0d %0d %0d", C#()::calls, C#(5)::calls, C#(100, byte)::calls);
    $display("constructor %0d", o.v);
  end
endmodule
