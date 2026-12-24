interface class I;
endclass

interface class J extends I;
endclass

class C implements J;
endclass

module top;
  C c;
  I i;
  J j;
  int ok;
  initial begin
    c = new;
    i = c;
    ok = $cast(i, null);
    $display("literal null: %0d %0d", ok, i == null);
    i = c;
    ok = $cast(i, j);
    $display("null J to I: %0d %0d", ok, i == null);
  end
endmodule
