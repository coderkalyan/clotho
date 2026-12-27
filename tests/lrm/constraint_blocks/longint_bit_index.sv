// A longint index selects one bit (11.5.1): with li == 2, x[li] == 0 holds for the 4-bit x values with
// bit 2 clear: 0 to 3 and 8 to 11.
module t;
  class C;
    rand bit [3:0] x;
    longint li = 2;
    constraint c { x[li] == 0; }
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
