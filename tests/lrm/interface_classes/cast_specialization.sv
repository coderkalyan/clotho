interface class Marker;
endclass

interface class I #(int N = 0);
endclass

class C implements Marker, I#(1);
endclass

module top;
  C c;
  Marker m;
  I#(1) i1;
  I#(2) i2;
  int ok;
  initial begin
    c = new;
    m = c;
    ok = $cast(i1, m);
    $display("I#(1): %0d", ok);
    ok = $cast(i2, m);
    $display("I#(2): %0d", ok);
  end
endmodule
