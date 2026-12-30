// The legal combinations of a unique group and another constraint on its members are
// equally likely (18.5.9). Here they are the six pairs with a < b.
module t;
  class C;
    rand bit [1:0] a, b;
    constraint u { unique {a, b}; }
    constraint order { a <= b; }
  endclass

  C c;
  int count[4][4];
  bit illegal_pair, skewed;

  initial begin
    c = new;
    repeat (6000) begin
      if (c.randomize() != 1) illegal_pair = 1;
      count[c.a][c.b]++;
    end
    foreach (count[i, j])
      if (i < j) begin
        if (count[i][j] <= 800 || count[i][j] >= 1200) skewed = 1;
      end
      else if (count[i][j] != 0) illegal_pair = 1;
    $display("illegal pair: %0d", illegal_pair);
    if (skewed) $display("uniform: wrong");
    else $display("uniform: ok");
  end
endmodule
