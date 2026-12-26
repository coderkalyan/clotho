// An argument of std::randomize() that no constraint mentions takes any value of its type,
// with and without a constraint block (18.3, 18.12).
module t;
  bit [1:0] a, b;
  int ret;
  bit seen_with[4], seen_without[4];
  bit ok;

  initial begin
    ok = 1;
    repeat (1000) begin
      ret = std::randomize(a, b) with { a == 1; };
      if (ret != 1 || a != 1) ok = 0;
      seen_with[b] = 1;
      ret = std::randomize(b);
      if (ret != 1 || a != 1) ok = 0;
      seen_without[b] = 1;
    end
    $display("returned 1 and a is 1: %0d", ok);
    $write("with:");
    foreach (seen_with[i]) if (seen_with[i]) $write(" %0d", i);
    $write("\nwithout:");
    foreach (seen_without[i]) if (seen_without[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
