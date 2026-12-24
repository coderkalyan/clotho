interface class A;
  parameter int N = 1;
  pure virtual function int fa();
endclass

interface class B;
  parameter int N = 2;
  pure virtual function int fb();
endclass

class C implements A, B;
  virtual function int fa();
    return A::N;
  endfunction
  virtual function int fb();
    return B::N;
  endfunction
endclass

module top;
  C c;
  initial begin
    c = new;
    $display("%0d %0d", c.fa(), c.fb());
  end
endmodule
