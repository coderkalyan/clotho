// The index k is 9, outside the 4-element array a, so a[k] is an evaluation error (7.4.5). Beside
// it the random term y == 3 cannot discard the error, which is in a disjunction (18.5.12). randomize()
// returns 0 and y keeps 7.
module t;
  class C;
    rand bit [3:0] y;
    bit a[4];
    int k = 9;
    constraint q { (a[k] == 1) || (y == 3); }
  endclass

  initial begin
    C c = new;
    int ok;
    c.y = 7;
    ok = c.randomize();
    $display("%0d %0d", ok, c.y);
  end
endmodule
