// `A::s` names a static block with no object (LRM 8.23, 18.5.10): it is queried in a property
// initializer and in a function of a class that has no block s. Every static block starts on.
class A; rand int x; static constraint s { x == 1; } endclass
class B;
  int z = A::s.constraint_mode();
  function int q();
    return A::s.constraint_mode();
  endfunction
endclass

module top;
  B b;
  initial begin
    b = new;
    $display("%0d %0d", b.z, b.q());
    $finish;
  end
endmodule
