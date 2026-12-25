interface class Root #(int N = 4, type T = int);
  pure virtual function int f();
endclass

interface class A extends Root#();
endclass

interface class B extends Root#(.T(int), .N(2 + 2));
endclass

interface class J extends A, B;
endclass

class C implements J;
  virtual function int f();
    return 12;
  endfunction
endclass

module top;
  C c;
  Root#(4) r;
  initial begin
    c = new;
    r = c;
    $display("%0d %0d", r.f(), J::N);
  end
endmodule
