// A constraint block that is switched off is not considered (18.9): neither an evaluation error
// nor a contradiction in it makes the call fail or report anything.
module t;
  class C;
    rand bit [3:0] n;
    logic [3:0] s[2] = '{4'bxxxx, 4'd1};
    bit [3:0] equal[2] = '{1, 1};
    bit [3:0] a[2] = '{1, 2};
    bit [3:0] empty[$];
    int outside = 7;
    constraint reduction { n == s.sum(); }
    constraint uniqueness { unique {equal}; }
    constraint membership { n inside {empty}; }
    constraint index { n == a[outside]; }
    constraint kept { n == 6; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.reduction.constraint_mode(0);
    c.uniqueness.constraint_mode(0);
    c.membership.constraint_mode(0);
    c.index.constraint_mode(0);
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
