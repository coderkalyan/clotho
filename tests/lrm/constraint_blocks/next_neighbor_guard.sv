// The guard removes the last iteration, which would read past the end.
// The differences between neighbors are 2, 1 and 5.
module top;
  class C;
    rand bit [2:0] x;
    int q[$] = {1, 3, 4, 9};
    constraint c { foreach (q[k]) (k < q.size() - 1) -> x != q[k + 1] - q[k]; }
  endclass

  C c;
  bit [7:0] seen;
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
