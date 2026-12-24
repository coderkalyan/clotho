interface class A;
  pure virtual function int fa();
endclass

interface class B;
  pure virtual function int fb();
endclass

interface class J extends A, B;
endclass

class C implements J;
  virtual function int fa();
    return 1;
  endfunction
  virtual function int fb();
    return 2;
  endfunction
endclass

module top;
  C c1, c2;
  A a;
  B b;
  J j;
  initial begin
    c1 = new;
    c2 = new;
    a = c1;
    b = c1;
    j = c1;
    $display("same object: %0d %0d", j == a, j == b);
    j = c2;
    $display("other object: %0d %0d", j == a, j == b);
  end
endmodule
