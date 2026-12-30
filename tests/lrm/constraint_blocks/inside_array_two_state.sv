// A set over state may be an array of 2-state elements: each element is an ordinary value, and the
// set is an input (LRM 11.4.13, 18.3). Here the state element 5 makes the guard true, so x is 3.
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] sa[2] = '{4'd1, 4'd5};
    constraint c { (4'd5 inside {sa}) -> x == 3; }
  endclass

  C c;
  bit failed;
  bit seen[16];

  initial begin
    c = new;
    repeat (300) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
