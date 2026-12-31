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

  int ok;

  initial begin
    a.x = 5;
    ok = a.randomize();
    $display("RA %0d x=%0d", ok, a.x);
    b.x = 5;
    ok = b.randomize();
    $display("RB %0d x=%0d", ok, b.x);
    c.x = 5;
    ok = c.randomize();
    $display("RC %0d x=%0d", ok, c.x);
    f.x = 5;
    ok = f.randomize();
    $display("RF %0d x=%0d", ok, f.x);
  end
endmodule
