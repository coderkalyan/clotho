// An evaluation error in a bound of an inside range is an error of the whole set, although the
// other bound or member would make the comparison false (LRM 11.4.13, 18.5.12). The call fails.
module t;
  class A;
    rand bit [2:0] y;
    logic [2:0] s = 3'bx;
    constraint c { !(3'd5 inside {[s:3'd2]}); }
  endclass

  class B;
    rand bit [2:0] y;
    logic [2:0] s = 3'bx;
    constraint c { !(3'd5 inside {[s:3'd2], y}); }
  endclass

  A a = new;
  B b = new;

  initial begin
    $display("RA %0d", a.randomize());
    $display("RB %0d", b.randomize());
  end
endmodule
