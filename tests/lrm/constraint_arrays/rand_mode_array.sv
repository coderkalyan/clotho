// rand_mode(0) on an array makes all its elements state variables: they keep
// their values, and the loop uses those. Called on the object, it includes the
// arrays.
module top;
  class C;
    rand bit [1:0] a[3], b[3];
    constraint c { foreach (a[i]) b[i] > a[i]; }
  endclass

  C c;
  bit [3:0] seen_a[3], seen_b[3];
  int fails;

  task run(string title);
    fails = 0;
    foreach (seen_a[i]) begin
      seen_a[i] = 0;
      seen_b[i] = 0;
    end
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen_a[i]) begin
        seen_a[i][c.a[i]] = 1;
        seen_b[i][c.b[i]] = 1;
      end
    end
    $display("%s: fails=%0d", title, fails);
    foreach (seen_a[i]) $display("  %0d: a=%b b=%b", i, seen_a[i], seen_b[i]);
  endtask

  initial begin
    c = new;

    c.a.rand_mode(0);
    c.a = '{0, 1, 2};
    run("a off");

    c.rand_mode(0);
    c.a.rand_mode(1);
    c.b = '{1, 2, 3};
    run("only a on");

    c.rand_mode(1);
    run("all on");
  end
endmodule
