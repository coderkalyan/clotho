// super.lim has to be a member of the base class of the randomized object. That of the
// caller's base class is not used.
module t;
  class Base;
    int other;
  endclass

  class C extends Base;
    rand bit [15:0] x;
  endclass

  class CallerBase;
    int lim = 200;
  endclass

  class Caller extends CallerBase;
    function int run(C c);
      return c.randomize() with { x == super.lim; };
    endfunction
  endclass

  C c;
  Caller caller;
  initial begin
    c = new;
    caller = new;
    $display("%0d", caller.run(c));
  end
endmodule
