// An evaluation error in the value of an `inside` is an error of the set (LRM 18.5.12), also when its constant
// range is empty: the comparisons of the value keep it, so the call fails. Without the error the empty set
// holds for no value (LRM 11.4.13), so `!(x inside {[LO:HI]})` holds.
module t;
  localparam logic [3:0] LO = 5, HI = 3;
  class A; rand logic [3:0] x; constraint c { !(x inside {[LO:HI]}); } endclass
  class B; rand logic [3:0] x; constraint c { !(x inside {[LO:HI]}); } endclass
  class C; rand logic [3:0] x; constraint c { !(x >= LO && x <= HI); } endclass
  class G; rand logic [3:0] x; rand bit y; constraint c { if (x inside {[LO:HI]}) y == 0; else y == 1; } endclass

  initial begin
    static A a = new;
    static B b = new;
    static C c = new;
    static G g = new;
    a.x = 'x;  a.x.rand_mode(0);
    b.x = 4'd6; b.x.rand_mode(0);
    c.x = 'x;  c.x.rand_mode(0);
    g.x = 'x;  g.x.rand_mode(0);
    $display("A %0d", a.randomize());
    $display("B %0d", b.randomize());
    $display("C %0d", c.randomize());
    $display("G %0d", g.randomize());
  end
endmodule
