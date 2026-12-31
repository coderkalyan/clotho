// default covers the values of the own type of a signed sum, which the comparison extends as the
// other items make it: beside an unsigned item the operands are zero-extended, so that the sum of
// -1 and -1 is 6 and that of 1 and -1 is 4, which nothing covers; beside a signed item both are
// sums of the type (18.5.3, 11.8.2).
module t;
  class C;
    rand bit signed [1:0] a, b;
    constraint unsigned_item { (a + b) dist {32'd1 := 1, default :/ 1}; }
  endclass

  class D;
    rand bit signed [1:0] a, b;
    constraint signed_item { (a + b) dist {1 := 1, default :/ 1}; }
  endclass

  C c;
  D d;
  int of_c[4][4], of_d[4][4];
  bit failed;

  // The number of pairs (a, b) that came, and whether one came.
  function automatic string pairs(int count[4][4]);
    int n;
    foreach (count[i, j]) n += count[i][j] > 0;
    return $sformatf("%0d pairs, (-1,-1) %0d, (1,-1) %0d, (1,1) %0d", n, count[3][3] > 0,
                     count[1][3] > 0, count[1][1] > 0);
  endfunction

  initial begin
    c = new;
    d = new;
    repeat (2000) begin
      if (c.randomize() != 1 || d.randomize() != 1) failed = 1;
      of_c[{c.a}][{c.b}]++;
      of_d[{d.a}][{d.b}]++;
    end
    if (failed) $display("a call failed");
    $display("beside an unsigned item: %s", pairs(of_c));
    $display("beside a signed item: %s", pairs(of_d));
  end
endmodule
