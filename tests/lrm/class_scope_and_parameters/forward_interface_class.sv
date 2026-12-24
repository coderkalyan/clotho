// 6.18: an interface class is declared forward as "interface class" or without a kind.
typedef interface class I;
typedef J;

class H;
  I i;
  J j;
endclass

interface class I;
  pure virtual function int one();
endclass

interface class J;
  pure virtual function int two();
endclass

class C implements I, J;
  virtual function int one();
    return 1;
  endfunction
  virtual function int two();
    return 2;
  endfunction
endclass

module t;
  H h = new;
  C c = new;
  initial begin
    h.i = c;
    h.j = c;
    $display("interface class %0d", h.i.one());
    $display("no kind %0d", h.j.two());
  end
endmodule
