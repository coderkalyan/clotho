// 7.4.5: in a slice of an unpacked array partly out of range each position
// follows the rule for an invalid index by itself: outside, it reads the default
// of the element type and drops the write; inside, it is not affected. With an x
// in the base every position is invalid. This is a ruling: 7.4.5 describes an
// invalid index but not such a slice.
module t;
  logic [7:0] m   [0:3] = '{8'h10, 8'h11, 8'h12, 8'h13};
  int         n   [0:3] = '{10, 11, 12, 13};
  logic [7:0] r   [0:1];
  int         k   [0:1];
  logic [7:0] src [0:1] = '{8'haa, 8'hbb};
  integer     i;
  initial begin
    i = 3;
    r = m[i +: 2];
    $display("read above %h %h", r[0], r[1]);
    k = n[i +: 2];
    $display("read above, int %0d %0d", k[0], k[1]);
    i = -1;
    r = m[i +: 2];
    $display("read below %h %h", r[0], r[1]);
    i = 'x;
    r = m[i +: 2];
    $display("read unknown %h %h", r[0], r[1]);
    i = 3;
    m[i +: 2] = src;
    $display("write above %h %h %h %h", m[0], m[1], m[2], m[3]);
    i = -1;
    m[i +: 2] = src;
    $display("write below %h %h %h %h", m[0], m[1], m[2], m[3]);
    i = 'x;
    m[i +: 2] = src;
    $display("write unknown %h %h %h %h", m[0], m[1], m[2], m[3]);
  end
endmodule
