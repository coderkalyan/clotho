// A set with a member of another sign than the value (LRM 11.4.13, 11.8.1). Each member is compared with
// the value on its own: `s == -1` holds for s = -1, and `s == 8'd7` for s = 7. Both are solutions.
module t;
  class C;
    rand bit signed [3:0] s;
    constraint c { s inside {-1, 8'd7}; }
  endclass

  C c;
  bit seen[16];

  initial begin
    c = new;
    repeat (300) if (c.randomize() == 1) seen[c.s & 4'hf] = 1;
    $write("s:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i > 7 ? i - 16 : i);
    $write("\n");
  end
endmodule
