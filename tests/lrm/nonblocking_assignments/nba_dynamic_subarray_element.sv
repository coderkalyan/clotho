// 10.4.2: the barred element may be in a dynamic subarray of a fixed-size array.
module top;
  int m [2][];

  initial begin
    m[0] = new[2];
    m[0][1] <= 1;
  end
endmodule
