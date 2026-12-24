interface class I;
endclass

class C implements I;
  rand int x;
endclass

module top;
  C c;
  I i;
  initial begin
    c = new;
    i = c;
    i.constraint_mode(0);
  end
endmodule
