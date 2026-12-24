// 12.7.3: in an expression the loop variable has the array's index type, here
// 4 bits, so 15 + 1 wraps to 0.
module t;
  typedef bit [3:0] nibble_t;
  int m [nibble_t];

  initial begin
    m[15] = 1;
    m[2] = 1;
    foreach (m[k]) $display("%0d %0d", k, k + 4'd1);
  end
endmodule
