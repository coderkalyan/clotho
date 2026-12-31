// In std::randomize() with, the random variable y is the index into a state array that is a
// subroutine argument (18.12.1). Each call uses the elements and the size of the array it is given.
module t;
  function automatic int pick(input bit [3:0] a[], output bit [2:0] y);
    int ok;
    ok = std::randomize(y) with { a[y] != 1; };
    return ok;
  endfunction

  bit [3:0] short_list[] = '{5, 1, 5};
  bit [3:0] long_list[] = '{1, 5, 1, 5, 5};
  bit failed;
  bit [2:0] y;
  bit seen_short[8], seen_long[8];

  initial begin
    repeat (200) begin
      if (pick(short_list, y) != 1) failed = 1;
      seen_short[y] = 1;
      if (pick(long_list, y) != 1) failed = 1;
      seen_long[y] = 1;
    end
    $display("failed: %0d", failed);
    $write("short:");
    foreach (seen_short[j]) if (seen_short[j]) $write(" %0d", j);
    $write("\nlong:");
    foreach (seen_long[j]) if (seen_long[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
