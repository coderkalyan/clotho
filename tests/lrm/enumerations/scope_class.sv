// 6.19, 8.23: members declared in a class are visible in it and in classes derived from it,
// and from outside through the class scope operator.
class Unit;
  typedef enum {IDLE, BUSY, DONE} state_t;
  state_t st;
  function void start();
    st = BUSY;
  endfunction
endclass

class Derived extends Unit;
  function void finish();
    st = DONE;
  endfunction
endclass

module top;
  Unit::state_t s;
  Derived d;
  initial begin
    d = new;
    d.start();
    s = d.st;
    $display("%s", s.name());
    d.finish();
    s = d.st;
    $display("%s", s.name());
    s = Unit::BUSY;
    $display("%0d", s);
  end
endmodule
