// 7.10.1: slice bounds are arbitrary integral expressions, used at their full
// value: unsigned ones are never negative, narrow signed ones can be, and wide ones
// are not cut to 32 or 64 bits.
module top;
  int q[$] = {10, 20, 30, 40};
  int r[$];
  bit [31:0] umax = 32'hFFFF_FFFF;
  bit [1:0] narrow = 2'b11;
  byte sb = -8'sd2;
  longint high = 64'sh1_0000_0001;
  longint low = -64'sd4294967295;  // the low 32 bits are 1
  bit [99:0] w = 100'd1 << 80;

  function void show(string tag);
    $write("%s %0d:", tag, r.size());
    for (int i = 0; i < r.size(); i++) $write(" %0d", r[i]);
    $write("\n");
  endfunction

  initial begin
    r = q[0:umax];
    show("unsigned 32");
    r = q[narrow:narrow];
    show("unsigned 2");
    r = q[sb:1];
    show("signed 8");
    r = q[0:high];
    show("high 64");
    r = q[low:2];
    show("low 64");
    r = q[1:w];
    show("high 100");
    r = q[w:$];
    show("low 100");
  end
endmodule
