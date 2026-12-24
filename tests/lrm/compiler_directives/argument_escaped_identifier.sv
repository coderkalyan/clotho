// A comma or right parenthesis in an escaped identifier does not end an actual
// argument (22.5.1). The identifier ends at the white space.
`define INTS(x, y) $display("%0d %0d", x, y)
module t;
  int \a,b) = 4;
  initial `INTS(\a,b) , 5);
endmodule
