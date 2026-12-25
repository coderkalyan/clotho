// 12.7.3: the loop variable of an associative array has the index type.
module top;
  int a[byte];
  int b[string];
  initial begin
    a[-3] = 1;
    b["abc"] = 1;
    foreach (a[i]) $display("%0d in %0d bits", i, $bits(i));
    foreach (b[s]) $display("%s of length %0d", s, s.len());
  end
endmodule
