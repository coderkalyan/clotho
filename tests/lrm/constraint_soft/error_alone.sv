// An x value or a zero divisor in a soft constraint fails the call (18.3, 11.4.3; docs/lrm/997.md).
// A missing element does not: `1 / a[k]` divides by nothing, so it is discarded (docs/lrm/989.md).
module t;
  class C;
    rand bit [7:0] x;
    int a[2] = '{1, 2};
    int k = 9, n = 0;
    logic [3:0] s = 4'b1x00;
    constraint divisor { soft x == 10 / n; }
    constraint unknown { soft x == s; }
    constraint missing { soft x == 1 / a[k]; }
    constraint kept { soft x == 7; }
  endclass

  C c;

  task automatic only(string name);
    c.divisor.constraint_mode(name == "divisor");
    c.unknown.constraint_mode(name == "unknown");
    c.missing.constraint_mode(name == "missing");
    c.x = 9;
    $display("%s %0d %0d", name, c.randomize(), c.x);
  endtask

  initial begin
    c = new;
    only("divisor");
    only("unknown");
    only("missing");
  end
endmodule
