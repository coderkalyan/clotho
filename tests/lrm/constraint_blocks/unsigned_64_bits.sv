// A 64-bit unsigned variable is compared as unsigned up to its highest value (18.3, 11.4.4).
module t;
  class C;
    rand bit [63:0] a;
    constraint c { a > 64'hFFFF_FFFF_FFFF_FFFB; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1 || c.a[63:2] != '1) failed = 1;
      seen[c.a[1:0]] = 1;
    end
    $display("failed: %0d", failed);
    $write("low bits:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
