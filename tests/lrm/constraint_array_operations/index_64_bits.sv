// All 64 bits and the sign of an index count (7.4.5). An unsigned u is never negative, so it cannot
// select a[-2] or a[-1], although 2**64 - 1 has the bits of -1. A signed s can. Values whose low 32
// bits alone would be a valid index are outside the array.
module t;
  class C;
    rand bit [63:0] u;
    rand longint s;
    bit [3:0] a[-2:1] = '{1, 4, 2, 3};
    constraint for_unsigned { a[u] != 4; }
    constraint for_signed { a[s] != 4; }
  endclass

  C c;
  bit failed, outside_u, outside_s;
  bit seen_u[2];
  bit seen_s[-2:1];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.u > 1) outside_u = 1;
      else seen_u[c.u] = 1;
      if (c.s < -2 || c.s > 1) outside_s = 1;
      else seen_s[c.s] = 1;
    end
    $display("failed: %0d", failed);
    $display("unsigned index outside: %0d", outside_u);
    $write("unsigned:");
    foreach (seen_u[j]) if (seen_u[j]) $write(" %0d", j);
    $display("\nsigned index outside: %0d", outside_s);
    $write("signed:");
    foreach (seen_s[j]) if (seen_s[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
