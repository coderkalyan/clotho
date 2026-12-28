// randomize() with can be used anywhere an expression can appear, also as an operand with
// an operator after its constraint block (18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  C c, d;
  int sum;

  initial begin
    c = new;
    d = new;
    if (c.randomize() with { x == 100; } == 1) $display("condition: %0d", c.x);
    sum = 10 + c.randomize() with { x == 200; } + 5;
    $display("sum: %0d, %0d", sum, c.x);
    $display("argument: %0d", c.randomize() with { x == 300; });
    if (c.randomize() with { x == 400; } && d.randomize() with { x == 500; })
      $display("both: %0d %0d", c.x, d.x);
  end
endmodule
