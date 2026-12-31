// A `disable soft` whose operand selects no variable is an evaluation error, also under a
// condition on random variables; a false condition on state variables removes it (18.5.7.1,
// 18.5.12, 18.5.13.2; docs/lrm/1009.md).
module t;
  class C;
    rand bit [1:0] a[2];
    rand bit g;
    int i = 5, z = 0;
    logic [1:0] li;
    bit on;
    constraint s { soft a[0] == 1; soft a[1] == 2; }
    constraint past { disable soft a[i]; }
    constraint zero { disable soft a[1 / z]; }
    constraint unknown { disable soft a[li]; }
    constraint removed { if (on) disable soft a[i]; }
    constraint maybe { if (g) disable soft a[i]; }
  endclass

  C c;

  task automatic only(string name);
    c.past.constraint_mode(name == "past");
    c.zero.constraint_mode(name == "zero");
    c.unknown.constraint_mode(name == "unknown");
    c.removed.constraint_mode(name == "removed");
    c.maybe.constraint_mode(name == "maybe");
  endtask

  initial begin
    c = new;
    only("past");
    $display("past %0d", c.randomize());
    only("zero");
    $display("zero %0d", c.randomize());
    only("unknown");
    $display("unknown %0d", c.randomize());
    only("maybe");
    $display("maybe %0d", c.randomize());
    only("removed");
    $display("removed %0d", c.randomize());
    $display("%0d %0d", c.a[0], c.a[1]);
  end
endmodule
