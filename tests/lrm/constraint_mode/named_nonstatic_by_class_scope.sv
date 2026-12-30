// A non-static constraint belongs to an object (LRM 18.9). `A::c` names the class, not an object,
// so the call is illegal.
class A;
  rand int x;
  constraint c { x == 3; }
endclass

module top;
  initial begin
    A::c.constraint_mode(0);
    $finish;
  end
endmodule
