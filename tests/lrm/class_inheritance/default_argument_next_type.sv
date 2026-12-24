// 8.17: an argument directly after default is by default an input of type logic; it
// does not take the direction and type of the last expanded argument.
module t;
  class Base;
    function new(int n, output int got);
      got = n + 1;
    endfunction
  endclass

  class Derived extends Base;
    int bits;
    logic flag;
    function new(default, flag);
      bits = $bits(flag);
      this.flag = flag;
    endfunction
  endclass

  initial begin
    Derived d;
    int got;
    d = new(4, got, 1'bx);
    $display("got %0d", got);
    $display("bits %0d flag %b", d.bits, d.flag);
  end
endmodule
