// An evaluation error in any member of an inside set is an error of the whole set, whether or
// not another member matches and in any order (LRM 11.3.5, 11.4.13, 18.3, 18.5.12). The call
// fails and leaves x as it was.
module t;
  class A;
    rand bit [3:0] x;
    logic [3:0] s = 4'bx;
    constraint c { 4'd1 inside {4'd1, s}; x == 3; }
  endclass

  class B;
    rand bit [3:0] x;
    logic [3:0] s = 4'bx;
    constraint c { 4'd1 inside {4'd1, s, x}; x == 3; }
  endclass

  class C;
    rand bit [3:0] x;
    logic [3:0] s = 4'bx;
    bit t1 = 1;
    constraint c { 4'd1 inside {4'(t1 || t1), s}; x == 3; }
  endclass

  class F;
    rand bit [3:0] x;
    logic [3:0] s = 4'bx;
    constraint c { x inside {3, s}; }
  endclass

  A a = new;
  B b = new;
  C c = new;
  F f = new;

  initial begin
    a.x = 5;
    $display("RA %0d x=%0d", a.randomize(), a.x);
    b.x = 5;
    $display("RB %0d x=%0d", b.randomize(), b.x);
    c.x = 5;
    $display("RC %0d x=%0d", c.randomize(), c.x);
    f.x = 5;
    $display("RF %0d x=%0d", f.randomize(), f.x);
  end
endmodule
