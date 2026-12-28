// 20.9, 6.24.3: an unpacked union can be streamed but is not of a bit-stream type, so $countones does not take it.
module top;
  union {
    byte first;
    int larger;
  } u;
  int n;
  initial begin
    u.first = 8'h03;
    n = $countones(u);
  end
endmodule
