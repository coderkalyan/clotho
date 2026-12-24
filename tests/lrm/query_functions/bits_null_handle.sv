// 20.6.2, 11.4.14.1: a null handle has no object, so it has no bits.
class C;
  int a;
endclass

module top;
  C c;
  initial begin
    $display("null %0d", $bits(c));
    c = new;
    $display("object %0d", $bits(c));
  end
endmodule
