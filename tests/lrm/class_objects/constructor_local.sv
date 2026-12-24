// 8.7: a constructor may be local. The methods of the class can still call it.
class Single;
  local static Single inst;
  int x = 3;
  local function new();
    x = x + 1;
  endfunction
  static function Single get();
    if (inst == null) inst = new;
    return inst;
  endfunction
endclass

module top;
  Single a, b;
  initial begin
    a = Single::get();
    b = Single::get();
    $display("x %0d, one object %0d", a.x, a == b);
  end
endmodule
