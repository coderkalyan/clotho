// Size 4 leaves no value for d[3], so the calls fail after the sizes are chosen.
// Both arrays keep their sizes and elements, and x keeps its value.
module top;
  class C;
    int n;
    rand bit [1:0] d[];
    rand bit [7:0] q[$];
    rand bit [7:0] x;
    constraint sizes { d.size() == n; q.size() == 5 - n; }
    constraint elements { foreach (d[i]) d[i] > i; }
  endclass

  C c;
  bit [1:0] old_d[2];
  bit [7:0] old_q[3], old_x;
  int ok, successes, resized, changes;

  initial begin
    c = new;
    c.n = 2;
    ok = c.randomize();
    $display("n=2: ok=%0d sizes=%0d %0d", ok, c.d.size(), c.q.size());
    foreach (old_d[i]) old_d[i] = c.d[i];
    foreach (old_q[i]) old_q[i] = c.q[i];
    old_x = c.x;
    c.n = 4;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      if (c.d.size() != 2 || c.q.size() != 3) resized++;
      else begin
        foreach (old_d[i]) if (c.d[i] != old_d[i]) changes++;
        foreach (old_q[i]) if (c.q[i] != old_q[i]) changes++;
      end
      if (c.x != old_x) changes++;
    end
    $display("n=4: successes=%0d resized=%0d changes=%0d", successes, resized, changes);
  end
endmodule
