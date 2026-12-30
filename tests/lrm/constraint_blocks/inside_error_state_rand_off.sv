// An error in a set that reads state fails the call whether or not x is random: rand_mode(0)
// makes x state, and the set of a range is an error when its bound is x (LRM 18.3, 18.5.12).
module t;
  class A;
    rand bit [3:0] x, y;
    logic [3:0] s = 4'bx;
    constraint c { x inside {4'd1, s}; y == 3; }
  endclass

  class B;
    bit [3:0] x = 1;
    rand bit [3:0] y;
    logic [3:0] s = 4'bx;
    constraint c { x inside {4'd1, s}; y == 3; }
  endclass

  class R;
    rand bit [3:0] x, y;
    logic [3:0] lo = 4'bx;
    bit [3:0] hi = 2;
    constraint c { !(x inside {[lo:hi]}); y == 3; }
  endclass

  class S;
    bit [3:0] x = 5;
    rand bit [3:0] y;
    logic [3:0] lo = 4'bx;
    bit [3:0] hi = 2;
    constraint c { !(x inside {[lo:hi]}); y == 3; }
  endclass

  A a = new;
  B b = new;
  R r = new;
  S s = new;
  int ok;

  initial begin
    a.x = 1;
    a.x.rand_mode(0);
    ok = a.randomize();
    $display("member rand_mode(0): %0d", ok);
    ok = b.randomize();
    $display("member state: %0d", ok);
    r.x = 5;
    r.x.rand_mode(0);
    ok = r.randomize();
    $display("range rand_mode(0): %0d", ok);
    ok = s.randomize();
    $display("range state: %0d", ok);
  end
endmodule
