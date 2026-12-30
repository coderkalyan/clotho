// Members are compared over their whole width. These differ only in bit 32 (18.5.4).
module t;
  class C;
    rand bit [63:0] a, b;
    constraint values {
      a inside {64'h0000_0000_0000_0001, 64'h0000_0001_0000_0001};
      b inside {64'h0000_0000_0000_0001, 64'h0000_0001_0000_0001};
    }
    constraint u { unique {a, b}; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[{c.a[32], c.b[32]}] = 1;
    end
    $display("failed: %0d", failed);
    $write("bit 32 of a and b:");
    foreach (seen[i]) if (seen[i]) $write(" %02b", i[1:0]);
    $write("\n");
  end
endmodule
