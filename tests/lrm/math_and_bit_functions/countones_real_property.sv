// 20.9, 6.24.3: the argument of $countones is of a bit-stream type, which a class with a real property is not.
module top;
  class C;
    byte a;
    real r;
  endclass
  C c = new;
  initial begin
    $display("%0d", $countones(c));
  end
endmodule
