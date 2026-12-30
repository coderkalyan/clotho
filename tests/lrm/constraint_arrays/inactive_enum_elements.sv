// An inactive element of enum type can hold a value without a name. a[0] has the
// default value 0, which has no name, and a[1] is A. Both are read as they are
// and kept, so x is 2 or 3.
module top;
  typedef enum bit [2:0] {A = 1, B = 4, C = 6} letter_t;

  class Pick;
    rand letter_t a[2];
    rand bit [1:0] x;
    constraint c { foreach (a[i]) x != a[i]; }
  endclass

  Pick c;
  bit [3:0] seen;
  int fails, changes;

  initial begin
    c = new;
    c.a.rand_mode(0);
    c.a[1] = A;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      if (c.a[0] != 0 || c.a[1] != A) changes++;
      seen[c.x] = 1;
    end
    $display("fails=%0d changes=%0d x=%b", fails, changes, seen);
  end
endmodule
