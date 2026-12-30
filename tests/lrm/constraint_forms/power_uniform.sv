// The legal combinations of base, exponent and result are equally likely (18.5.9). There are
// 16, because the result follows from the operands, though some results are more common.
module t;
  class C;
    rand bit [1:0] b, e;
    rand bit [7:0] y;
    constraint p { y == b ** e; }
  endclass

  C c;
  int count[4][4];
  bit failed, skewed;

  initial begin
    c = new;
    repeat (8000) begin
      if (c.randomize() != 1) failed = 1;
      count[c.b][c.e]++;
    end
    foreach (count[i, j]) if (count[i][j] <= 350 || count[i][j] >= 650) skewed = 1;
    $display("failed: %0d", failed);
    if (skewed) $display("uniform: wrong");
    else $display("uniform: ok");
  end
endmodule
