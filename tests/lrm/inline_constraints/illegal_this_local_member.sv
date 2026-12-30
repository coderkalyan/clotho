// A local member of the object cannot be named with this outside its class. The caller's
// variable is not used instead.
module t;
  class C;
    rand bit [15:0] x;
    local int n = 1;
  endclass

  class Caller;
    int n = 2;

    function int run(C c);
      return c.randomize() with { x == this.n; };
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
