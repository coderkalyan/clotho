// A loop over a random vector takes its declared bit indices. In both vectors a
// bit is at least the bit with the next lower index: the higher index is the
// more significant bit of v and the less significant bit of w.
module top;
  class C;
    rand bit [5:3] v;
    rand bit [0:2] w;
    constraint cv { foreach (v[b]) b > 3 -> v[b] >= v[b - 1]; }
    constraint cw { foreach (w[b]) b > 0 -> w[b] >= w[b - 1]; }
  endclass

  C c;
  bit [7:0] seen_v, seen_w;
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen_v[c.v] = 1;
      seen_w[c.w] = 1;
    end
    $display("fails=%0d v=%b w=%b", fails, seen_v, seen_w);
  end
endmodule
