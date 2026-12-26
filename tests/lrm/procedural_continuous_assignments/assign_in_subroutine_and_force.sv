// LRM 10.6.1, 10.6.2: a procedural `assign` in a subroutine overrides the assignments of a variable
// that a procedural block forces, at once and delayed, and leaves other variables alone.
package pkg;
  int g = 1;
  function void take();
    assign g = 3;
  endfunction
endpackage

class C;
  static int s = 1;
  static function void take();
    assign s = 4;
  endfunction
endclass

module top;
  int first = 0;
  int x = 1;

  task take;
    assign x = 5;
  endtask

  initial begin
    force x = 1;
    release x;
    take;
    x = 6;
    x <= 7;
    x <= #1 8;
    #2 $display("%0d %0d", x, first);
    force x = 2;
    #1 $display("%0d", x);
    release x;
    #1 $display("%0d", x);
    deassign x;
    x <= #1 8;
    #2 $display("%0d", x);

    force C::s = 2;
    release C::s;
    C::take();
    C::s <= #1 8;
    #2 $display("%0d %0d", C::s, first);

    force pkg::g = 2;
    release pkg::g;
    pkg::take();
    pkg::g <= #1 8;
    #2 $display("%0d %0d", pkg::g, first);
  end
endmodule
