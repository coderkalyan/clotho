// 11.5.1, 7.4.5: past the end of a 65536-bit vector an address is still
// invalid; it is not reduced to 16 bits. Writing z shows a stray write.
module t;
  logic [65535:0] v, saved;
  integer         i;
  initial begin
    v = {8192{8'hA5}};
    saved = v;
    i = 70000;
    $display("above %b %b", v[i], v[i +: 8]);
    v[i] = 1'bz;
    v[i +: 8] = 8'hzz;
    $display("above unchanged %b", v === saved);
    i = -1;
    $display("below %b", v[i]);
    v[i] = 1'bz;
    $display("below unchanged %b", v === saved);
    i = 'x;
    $display("unknown %b %b", v[i], v[i +: 8]);
    v[i] = 1'bz;
    v[i +: 8] = 8'hzz;
    $display("unknown unchanged %b", v === saved);
  end
endmodule
