// While y is inactive, the loop body uses its current value and keeps it.
module top;
  class C;
    rand bit [2:0] x, y;
    int q[$] = {1, 3};
    constraint c { foreach (q[i]) x >= y + q[i]; }
  endclass

  C c;

  task run(string mode);
    bit [7:0] seen_x, seen_y;
    int fails;
    seen_x = 0;
    seen_y = 0;
    fails = 0;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen_x[c.x] = 1;
      seen_y[c.y] = 1;
    end
    $display("%s fails=%0d x=%b y=%b", mode, fails, seen_x, seen_y);
  endtask

  initial begin
    c = new;
    run("active");
    c.y.rand_mode(0);
    c.y = 4;
    run("inactive");
    c.y.rand_mode(1);
    run("active");
  end
endmodule
