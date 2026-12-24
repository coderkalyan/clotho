interface class I;
endclass

class C implements I;
endclass

class D implements I;
endclass

module top;
  C c;
  D d;
  I r;
  bit sel;
  initial begin
    c = new;
    d = new;
    r = sel ? c : d;
  end
endmodule
