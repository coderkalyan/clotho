// In a value range, $ is a bound beside a colon, and not an operand of a tolerance.
module t;
  class C;
    rand bit [2:0] x;
    constraint c { x inside {[$ +/- 1]}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d, in range: %0d", ok, c.x <= 1);
  end
endmodule
