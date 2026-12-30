// An unsized '1 in a set is compared with the value on its own, so it has the width of the value (LRM
// 5.7.1, 11.4.13): x inside {0, '1} holds for x = 0 and x = 15 of a 4-bit x.
module t;
  class C;
    rand bit [3:0] x;
    constraint k { x inside {0, '1}; }
  endclass

  C c;
  bit seen[16];

  initial begin
    c = new;
    repeat (300) if (c.randomize() == 1) seen[c.x] = 1;
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
