// 7.4.5, 7.6: an indexed slice of an unpacked array names the same addresses
// as an indexed part-select and keeps the left-to-right order of the array.
module t;
  int down [7:0];
  int up   [0:7];
  int r    [0:1];
  int i;
  initial begin
    for (int k = 0; k < 8; k++) begin
      down[k] = k;
      up[k] = k;
    end
    i = 2;
    r = down[i +: 2];
    $display("down+ %0d %0d", r[0], r[1]);
    r = up[i +: 2];
    $display("up+ %0d %0d", r[0], r[1]);
    i = 5;
    r = down[i -: 2];
    $display("down- %0d %0d", r[0], r[1]);
    r = up[i -: 2];
    $display("up- %0d %0d", r[0], r[1]);
  end
endmodule
