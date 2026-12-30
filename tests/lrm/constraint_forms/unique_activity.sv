// The arguments of randomize() decide which members are random for that call. The others keep
// their values, and the random one differs from them (18.5.4, 18.11).
module t;
  class C;
    rand bit [1:0] a, b;
    bit [1:0] k;
    constraint u { unique {a, b, k}; }
  endclass

  C c;
  bit failed;
  bit seen[4];

  initial begin
    c = new;
    c.b = 1;
    c.k = 2;
    repeat (200) begin
      if (c.randomize(a) != 1 || c.b != 1 || c.k != 2) failed = 1;
      seen[c.a] = 1;
    end
    $display("randomize(a) failed: %0d", failed);
    $write("a:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
