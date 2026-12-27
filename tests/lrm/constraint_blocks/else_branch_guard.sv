// A true condition removes the else branch, which would read q[-1] for i = 0.
// The excluded values are 1 (first element), 2 and 3 (differences).
module top;
  class C;
    rand bit [2:0] x;
    int q[$] = {1, 3, 6};
    constraint c {
      foreach (q[i])
        if (i == 0) x != q[0];
        else x != q[i] - q[i - 1];
    }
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
