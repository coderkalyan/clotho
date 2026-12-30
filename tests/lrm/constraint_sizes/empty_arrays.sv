// Random arrays that were never given an element stay empty. Their loops give no
// constraint, although no 2-bit element could satisfy them, and x is random.
module top;
  class C;
    rand bit [1:0] d[];
    rand bit [1:0] q[$];
    rand bit [1:0] x;
    constraint in_d { foreach (d[i]) d[i] > 3; }
    constraint in_q { foreach (q[i]) q[i] > 3; }
  endclass

  C c;
  bit [3:0] seen;
  int fails, filled;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.d.size() != 0 || c.q.size() != 0) filled++;
      seen[c.x] = 1;
    end
    $display("fails=%0d filled=%0d x=%b", fails, filled, seen);
  end
endmodule
