// A set with a member of another sign than the value (LRM 11.4.13, 11.8.1). 8'd7 is unsigned, so
// the set is compared as unsigned, where the signed value -1 and the member -1 are equal: s is -1
// or 7, both solutions.
module t;
  class C;
    rand bit signed [3:0] s;
    constraint c { s inside {-1, 8'd7}; }
  endclass

  C c;
  bit seen[16];

  initial begin
    c = new;
    repeat (300) if (c.randomize() == 1) seen[c.s] = 1;
    $write("s:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i > 7 ? i - 16 : i);
    $write("\n");
  end
endmodule
