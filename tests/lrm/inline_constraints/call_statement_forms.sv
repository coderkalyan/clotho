// A call with an inline block can be cast to void, be the operand of ! in a condition, and
// be the expression of an assertion (13.5, 16.3, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    constraint low { x < 1000; }
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize() with { x == 100; });
    $display("void: %0d", c.x);
    if (!c.randomize() with { x == 200; }) $display("condition: failed");
    else $display("condition: %0d", c.x);
    assert (c.randomize() with { x == 300; }) $display("assert: %0d", c.x);
    else $display("assert: failed");
    assert (c.randomize() with { x == 2000; }) $display("no solution: passed");
    else $display("no solution: %0d", c.x);
  end
endmodule
