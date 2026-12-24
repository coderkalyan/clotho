interface class Root #(type T = int);
  pure virtual function string f();
endclass

interface class A extends Root#(bit);
endclass

interface class B extends Root#(logic);
endclass

interface class J extends A, B;
  typedef byte T;
  pure virtual function string f();
endclass

class C implements J;
  virtual function string f();
    return "C";
  endfunction
endclass

module top;
  C c;
  Root#(bit) rb;
  Root#(logic) rl;
  initial begin
    c = new;
    rb = c;
    rl = c;
    $display("%s %s %0d", rb.f(), rl.f(), $bits(J::T));
  end
endmodule
