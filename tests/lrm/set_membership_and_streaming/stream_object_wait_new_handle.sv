// 9.4.3: a wait on the bits of an object ends when the variable refers to another object for which it holds.
module top;
  class C;
    byte a;
  endclass
  C c = new, other = new;
  initial begin
    other.a = 1;
    #1 c = other;
  end
  initial begin
    wait ($countones(c) == 1);
    $display("%0t", $time);
  end
endmodule
