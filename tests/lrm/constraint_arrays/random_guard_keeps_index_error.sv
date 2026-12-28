// A random condition does not remove the error of an index in the constraint it
// implies: m = 0 does not avoid it. The variables keep their values.
module top;
  class PastEnd;
    rand bit m;
    rand bit [1:0] a[2];
    int k = 2;
    constraint c { m -> a[k] == 1; }
  endclass

  class Unknown;
    rand bit m;
    rand bit [1:0] a[2];
    logic [1:0] k = 2'b0x;
    constraint c { m -> a[k] == 1; }
  endclass

  class Cfg;
    int k;
  endclass

  class NullHandle;
    rand bit m;
    rand bit [1:0] a[2];
    Cfg h;
    constraint c { m -> a[h.k] == 1; }
  endclass

  PastEnd p;
  Unknown u;
  NullHandle n;
  int successes_p, successes_u, successes_n;
  int changes_p, changes_u, changes_n;

  initial begin
    p = new;
    u = new;
    n = new;
    p.m = 1;
    u.m = 1;
    n.m = 1;
    p.a = '{2, 3};
    u.a = '{2, 3};
    n.a = '{2, 3};
    repeat (20) begin
      if (p.randomize() != 0) successes_p++;
      if (u.randomize() != 0) successes_u++;
      if (n.randomize() != 0) successes_n++;
      if (p.m != 1 || p.a[0] != 2 || p.a[1] != 3) changes_p++;
      if (u.m != 1 || u.a[0] != 2 || u.a[1] != 3) changes_u++;
      if (n.m != 1 || n.a[0] != 2 || n.a[1] != 3) changes_n++;
    end
    $display("past the end: successes=%0d changes=%0d", successes_p, changes_p);
    $display("unknown: successes=%0d changes=%0d", successes_u, changes_u);
    $display("null handle: successes=%0d changes=%0d", successes_n, changes_n);
  end
endmodule
