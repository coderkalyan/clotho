// a[2] does not exist, but the other operand of || is true. The guard is then
// true, whichever operand is on the left, and x is 3 in every solution.
module top;
  class ErrorRight;
    rand bit [1:0] a[2], x;
    int k = 2;
    constraint c { (k > 1 || a[k] == 2) -> x == 3; }
  endclass

  class ErrorLeft;
    rand bit [1:0] a[2], x;
    int k = 2;
    constraint c { (a[k] == 2 || k > 1) -> x == 3; }
  endclass

  ErrorRight r;
  ErrorLeft l;
  bit [3:0] seen_r, seen_l;
  int fails_r, fails_l;

  initial begin
    r = new;
    l = new;
    repeat (100) begin
      if (r.randomize() != 1) fails_r++;
      if (l.randomize() != 1) fails_l++;
      seen_r[r.x] = 1;
      seen_l[l.x] = 1;
    end
    $display("right: fails=%0d x=%b", fails_r, seen_r);
    $display("left: fails=%0d x=%b", fails_l, seen_l);
  end
endmodule
