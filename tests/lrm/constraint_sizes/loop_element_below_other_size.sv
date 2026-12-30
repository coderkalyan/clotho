// Size constraints are solved first and iterative constraints next (LRM 18.5.7.1), but only
// the size of the array a foreach iterates is state in it. b has an element or two, each
// below a.size(), so no call chooses a.size() = 0: it is chosen with the elements in view.
module top;
  class C;
    rand bit [7:0] a[], b[];
    constraint s { b.size() inside {[1:2]}; a.size() inside {[0:2]}; }
    constraint e { foreach (b[i]) b[i] < a.size(); }
  endclass

  C c;
  bit seen[3];
  int fails, wrong;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      seen[c.a.size()] = 1;
      foreach (c.b[i]) if (c.b[i] >= c.a.size()) wrong++;
    end
    $display("fails=%0d wrong=%0d a: %0d %0d %0d", fails, wrong, seen[0], seen[1], seen[2]);
  end
endmodule
