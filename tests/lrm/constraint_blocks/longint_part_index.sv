// A part-select from a longint index (11.5.1): with li == 2, x[li +: 2] == 0 holds for x[3:2] == 0,
// so x is 0 to 3.
module t;
  class C;
    rand bit [3:0] x;
    longint li = 2;
    constraint c { x[li +: 2] == 0; }
  endclass

  initial begin
    C c = new;
    bit seen[16];
    repeat (1000) begin
      if (c.randomize()) seen[c.x] = 1;
    end
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
