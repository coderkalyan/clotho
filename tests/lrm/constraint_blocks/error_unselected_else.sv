// The else branch is not selected when its guard is true, so an error in it is no error: the call
// succeeds and reports nothing (LRM 18.5.6, 18.5.12).
module t;
  class H;
    int v = 1;
  endclass

  class Else;
    rand bit [3:0] y;
    H d;
    constraint c { if (d == null) y == 3; else y == d.v; }
  endclass

  Else e = new;
  int bad;

  initial begin
    repeat (20) if (e.randomize() != 1 || e.y != 3) bad++;
    $display("else bad %0d", bad);
  end
endmodule
