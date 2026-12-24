// 7.2.2: default member values initialize a variable of the type; a member
// without one gets the default value of its type. From the clause's example.
module t;
  localparam int constant = 4;
  typedef struct {
    int addr = 1 + constant;
    int crc;
  } packet1;
  packet1 p1;

  initial $display("%0d %0d", p1.addr, p1.crc);
endmodule
