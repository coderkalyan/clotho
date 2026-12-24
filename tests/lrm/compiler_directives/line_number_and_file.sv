// `line gives the following line its number and file name, for each of the levels
// 0, 1 and 2, and each line after it the next number (22.12, 22.13).
module t;
  initial begin
`line 1 "inner.v" 1
    $display("%s %0d", `__FILE__, `__LINE__);
`line 20 "outer.v" 2
    $display("%s %0d", `__FILE__, `__LINE__);
`line 100 "orig.v" 0
    $display("%s %0d", `__FILE__, `__LINE__);

    // line 102
    $display("%s %0d", `__FILE__, `__LINE__);
  end
endmodule
