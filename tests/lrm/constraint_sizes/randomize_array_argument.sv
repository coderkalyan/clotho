// With randomize(d), the size and the elements of d are random and n is state.
// The array gets the size n, and n does not change.
module top;
  class C;
    rand bit [1:0] d[];
    rand bit [3:0] n;
    constraint c { d.size() == n; }
  endclass

  C c;
  bit [3:0] seen;
  int fails, wrong_size, changes;

  initial begin
    c = new;
    for (int n = 3; n > 0; n -= 2) begin
      c.n = n;
      fails = 0;
      wrong_size = 0;
      changes = 0;
      seen = 0;
      repeat (200) begin
        if (c.randomize(d) != 1) fails++;
        if (c.d.size() != n) wrong_size++;
        if (c.n != n) changes++;
        for (int i = 0; i < c.d.size(); i++) seen[c.d[i]] = 1;
      end
      $display("n=%0d fails=%0d wrong_size=%0d changes=%0d d=%b", n, fails, wrong_size,
               changes, seen);
    end
  end
endmodule
