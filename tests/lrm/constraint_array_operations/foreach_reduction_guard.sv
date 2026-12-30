// A reduction that guards a `foreach` decides for all its iterations together, with the
// elements it reads (18.5.5, 18.5.7).
module t;
  class C;
    rand bit [3:0] a[3];
    rand bit [3:0] d[4];
    constraint c {
      if (a.sum() with (int'(item)) > 20) foreach (d[k]) d[k] > 7;
      else foreach (d[k]) d[k] < 8;
    }
  endclass

  C c = new;
  bit failed, wrong;
  bit seen[2];

  initial begin
    repeat (200) begin
      bit over;
      if (c.randomize() != 1) failed = 1;
      over = int'(c.a[0]) + int'(c.a[1]) + int'(c.a[2]) > 20;
      foreach (c.d[k]) if ((c.d[k] > 7) != over) wrong = 1;
      seen[over] = 1;
    end
    $display("failed: %0d, wrong: %0d, sides: %0d%0d", failed, wrong, seen[0], seen[1]);
  end
endmodule
