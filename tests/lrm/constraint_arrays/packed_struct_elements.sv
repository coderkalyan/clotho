// A constraint can refer to a member of an element and to the whole element,
// which is the vector {lo, hi}. The value 1 is lo = 0, hi = 1.
module top;
  typedef struct packed {
    bit [1:0] lo;
    bit [1:0] hi;
  } range_t;

  class C;
    rand range_t a[2];
    constraint c {
      foreach (a[i]) a[i].lo < a[i].hi;
      a[1] != 1;
    }
  endclass

  C c;
  bit [15:0] seen[2];
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      foreach (seen[i]) seen[i][c.a[i]] = 1;
    end
    $display("fails=%0d", fails);
    foreach (seen[i]) $display("a[%0d] seen=%b", i, seen[i]);
  end
endmodule
