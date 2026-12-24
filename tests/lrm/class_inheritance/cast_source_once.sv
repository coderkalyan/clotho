// 6.24.2: the source is an expression; checking and assigning evaluate it once.
module t;
  class Base;
  endclass

  class Derived extends Base;
    int id;
  endclass

  int calls = 0;

  function automatic Base make();
    Derived d = new;
    calls = calls + 1;
    d.id = calls;
    return d;
  endfunction

  initial begin
    Derived d;
    int ok;
    ok = $cast(d, make());
    $display("result %0d calls %0d id %0d", ok, calls, d.id);
  end
endmodule
