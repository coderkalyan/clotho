// 20.9, 11.4.14.1, 8.18: a local member of the base class is not accessible in a derived class, so an object cannot be
// counted there, not even through this.
class Base;
  local byte a = 7;
endclass
class Derived extends Base;
  function int count();
    return $countones(this);
  endfunction
endclass
module top;
  Derived d = new;
  initial begin
    $display("%0d", d.count());
  end
endmodule
