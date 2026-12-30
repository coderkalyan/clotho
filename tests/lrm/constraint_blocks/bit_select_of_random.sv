// The loop variable selects a different bit of the random variable each time.
module top;
  class C;
    rand bit [3:0] x;
    bit q[$] = {1, 0, 1, 1};
    constraint c { foreach (q[i]) x[i] == q[i]; }
  endclass

  C c;
  bit [15:0] seen;
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
