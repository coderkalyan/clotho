// A constant member is compared with the value on its own, so a member that holds is a solution whatever
// the other members are (LRM 11.4.13). M is -1 and the member -1 holds for it, so x is any value under 4.
module t;
  class C;
    localparam bit signed [3:0] M = -1;
    rand bit [7:0] x;
    constraint k { M inside {-1, x}; x < 4; }
  endclass

  C c;
  bit seen[8];

  initial begin
    c = new;
    repeat (300) if (c.randomize() == 1) seen[c.x] = 1;
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
