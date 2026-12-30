// b's size is chosen with the sizes, one half each of 1 and 3, unless a constraint in force
// relates it to elements of a; then it waits for a and is chosen with them, where 3 has
// three of the four solutions (LRM 18.5.7.1, 18.5.9). A constraint of a block that is off
// (18.9), or behind a false guard (18.5.12), is not in force.
module top;
  class C;
    rand bit [3:0] a[], b[];
    rand bit [3:0] x;
    bit g;
    constraint s { a.size() == 1; b.size() inside {1, 3}; x == b.size(); }
    constraint e { foreach (a[i]) a[i] < x; }
    constraint w { foreach (a[i]) b.size() > a[i]; }
    constraint v { if (g) foreach (a[i]) b.size() > a[i]; }
    constraint u { (g && a[0] < 4) -> b.size() > a[0]; }
  endclass

  C c;

  task automatic count(string name, int low, int high);
    int three, fails;
    repeat (2000) begin
      if (c.randomize() != 1) fails++;
      if (c.b.size() == 3) three++;
    end
    if (fails == 0 && three > low && three < high) $display("%s: ok", name);
    else $display("%s: fails=%0d three=%0d", name, fails, three);
  endtask

  initial begin
    c = new;
    c.w.constraint_mode(0);
    count("off and false", 890, 1110);
    c.g = 1;
    c.w.constraint_mode(1);
    count("in force", 1400, 1600);
  end
endmodule
