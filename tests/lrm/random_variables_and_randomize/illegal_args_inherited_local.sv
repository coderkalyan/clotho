// A local property is not visible in a subclass (8.18), so a method of the subclass
// cannot give it as an argument of randomize().
class Base;
  local rand int secret;
endclass

class Derived extends Base;
  function int f();
    return randomize(secret);
  endfunction
endclass

module top;
  Derived p = new;
  int ok;

  initial begin
    ok = p.f();
  end
endmodule
