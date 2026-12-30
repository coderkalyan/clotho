// A constraint that is true whatever the random values are uses no size, but a solve still
// evaluates what is below an -> with a random condition, and an error there is one of the
// constraint (18.5.12, Figure 18-3): an element there waits for the size of its array. The
// guard of a foreach uses a size, whether or not the loop's own array gets one.
module top;
  class Element;
    bit g = 1;
    rand bit [1:0] x;
    rand bit [7:0] d[$:3];
    constraint s { d.size() == 2; }
    constraint c { (x == 1) -> ((d[1] == 5) -> g); }
    constraint t { ((d[0] == 1) -> g) || x == 3; }
  endclass

  class Guard;
    rand bit a[2];
    rand bit [7:0] b[$:3];
    constraint c { if (b.size() > 1) foreach (a[i]) a[i] == 1; }
  endclass

  Element e;
  Guard o;
  int fails, wrong;
  bit low, high;

  initial begin
    e = new;
    o = new;
    repeat (100) begin
      e.d.delete();
      o.b.delete();
      if (e.randomize() != 1 || o.randomize() != 1) fails++;
      if (e.d.size() != 2) wrong++;
      if (o.b.size() > 1) begin
        high = 1;
        if (o.a[0] != 1 || o.a[1] != 1) wrong++;
      end else low = 1;
    end
    $display("fails=%0d wrong=%0d low=%0d high=%0d", fails, wrong, low, high);
  end
endmodule
