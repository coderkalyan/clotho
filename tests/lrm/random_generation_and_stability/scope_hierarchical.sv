// 18.12.1, 23.6: a hierarchical name of an argument, in the constraint block, is that
// argument. The variable of the same name in another instance is state.
module sub;
  bit [7:0] x;
  int ok;
  function void go();
    ok = std::randomize(x) with { x == top.s2.x + 8'd1; };
  endfunction
endmodule

module top;
  sub s1();
  sub s2();
  int x, ok;
  bit [3:0] y;

  initial begin
    x = 1;
    ok = std::randomize(x) with { top.x == 7; };
    $display("in the block %0d %0d", ok, x);
    x = 1;
    ok = std::randomize(x) with { x > 0; x < 100; x + top.x == 14; };
    $display("with the simple name %0d %0d", ok, x);
    x = 1;
    ok = std::randomize(x) with { top.x > 3 -> x < 0; x > 3; };
    $display("guard %0d %0d", ok, x);
    ok = std::randomize(y) with { top.y[0] == 1; top.y[3:1] == 3'd2; };
    $display("selects %0d %0d", ok, y);
    s1.x = 10;
    s2.x = 20;
    s1.go();
    s2.go();
    $display("another instance %0d %0d", s1.ok, s1.x);
    $display("own instance %0d %0d", s2.ok, s2.x);
  end
endmodule
