interface class I #(type T = int);
endclass

class C implements I#(byte);
endclass

module top;
  C c;
  I#(byte) h;
  initial begin
    c = new;
    h = c;
    $display("%0d", (h.T)'(3.45));
  end
endmodule
