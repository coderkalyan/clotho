// ERROR && FALSE is FALSE, with the error on either side, so the loop is
// removed and all values of x are legal.
module top;
  class Item;
    int v;
  endclass

  class ErrorLeft;
    rand bit [2:0] x;
    Item h;
    int q[$] = {1, 2};
    constraint c { (h.v == 1 && h != null) -> foreach (q[i]) x != q[i]; }
  endclass

  class ErrorRight;
    rand bit [2:0] x;
    Item h;
    int q[$] = {5, 6};
    constraint c { (h != null && h.v == 1) -> foreach (q[i]) x != q[i]; }
  endclass

  ErrorLeft l;
  ErrorRight r;
  bit [7:0] seen_l, seen_r;
  int fails_l, fails_r;

  initial begin
    l = new;
    r = new;
    repeat (400) begin
      if (l.randomize() != 1) fails_l++;
      if (r.randomize() != 1) fails_r++;
      seen_l[l.x] = 1;
      seen_r[r.x] = 1;
    end
    $display("left fails=%0d seen=%b", fails_l, seen_l);
    $display("right fails=%0d seen=%b", fails_r, seen_r);
  end
endmodule
