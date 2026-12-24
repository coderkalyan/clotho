package p;
  interface class I;
    pure virtual function int f();
  endclass
  interface class K #(int N = 1);
    pure virtual function int g();
  endclass
endpackage

interface class J extends p::I, p::K#(3);
endclass

class C implements J;
  virtual function int f();
    return 1;
  endfunction
  virtual function int g();
    return 2;
  endfunction
endclass

class D implements p::K#(3);
  virtual function int g();
    return 4;
  endfunction
endclass

module top;
  C c;
  D d;
  p::I i;
  p::K#(3) k;
  initial begin
    c = new;
    d = new;
    i = c;
    k = c;
    $display("C: %0d %0d", i.f(), k.g());
    k = d;
    $display("D: %0d", k.g());
  end
endmodule
