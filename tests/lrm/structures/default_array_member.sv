// 7.2.2: an unpacked array member can have a default member value, given by an
// assignment pattern. From the clause's example.
module t;
  struct {
    int  crc;
    byte data[4] = '{4{1}};
  } p1;

  initial
    $display("%0d %0d %0d %0d", p1.data[0], p1.data[1], p1.data[2], p1.data[3]);
endmodule
