// 8.7: once the base constructor has completed, every property of the class is
// initialized, also one without a default. A value written before is lost.
class Base;
  function new();
    setup();
  endfunction
  virtual function void setup();
  endfunction
endclass

class Derived extends Base;
  int plain;
  int given = 3;
  virtual function void setup();
    plain = 7;
    given = 8;
  endfunction
endclass

module top;
  Derived d;
  initial begin
    d = new;
    $display("no default %0d", d.plain);
    $display("default %0d", d.given);
  end
endmodule
