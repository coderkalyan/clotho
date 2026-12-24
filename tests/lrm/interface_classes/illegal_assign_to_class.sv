interface class I;
endclass

class C implements I;
endclass

module top;
  C c, d;
  I i;
  initial begin
    c = new;
    i = c;
    d = i;
  end
endmodule
