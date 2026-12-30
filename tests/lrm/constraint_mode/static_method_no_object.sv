// A constraint that is not static belongs to an object (LRM 18.9). A static method has
// no object, so it cannot name the constraint.
class A;
  rand int x;
  constraint c { x == 3; }
  static function void off();
    c.constraint_mode(0);
  endfunction
endclass

module top;
  initial begin
    A::off();
    $finish;
  end
endmodule
