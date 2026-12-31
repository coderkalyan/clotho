// The initializer of a static variable of a subroutine runs exactly once (6.21), though
// another initializer calls the subroutine, a ref port shares the variable (23.3.3.2), or a force names
// it (10.6.2).
package p;
  function int start();
    $display("start");
    return 7;
  endfunction

  class shared;
    static function int read();
      static int c = start();
      return c;
    endfunction
  endclass
  int early_shared = shared::read();

  class forced;
    static function int read();
      static int c = start();
      return c;
    endfunction
  endclass
  int early_forced = forced::read();
endpackage

interface bus;
  function int read();
    static int c = p::start();
    return c;
  endfunction
endinterface

module child (
    ref int r
);
  initial #1 $display("child %0d", r);
endmodule

module top;
  typedef class second;
  class first;
    static int s = second::read();
  endclass
  class second;
    static function int read();
      static int c = p::start();
      return c;
    endfunction
  endclass

  int early_bus = b.read();
  bus b();

  child u(p::shared::read.c);

  initial begin
    #2 $display("values %0d %0d %0d", p::shared::read(), p::forced::read(), second::read());
    $display("bus %0d", b.read());
    force first::s = 1;
    force p::forced::read.c = 2;
    force second::read.c = 3;
    #1 $display("values %0d %0d %0d", p::shared::read(), p::forced::read(), second::read());
  end
endmodule
