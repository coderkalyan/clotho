// 11.5.1: a part-select wholly out of range, or with an x or z in its base,
// reads x in every bit.
module t;
  logic [7:0] v = 8'hFF;
  integer     i;
  initial begin
    i = 8;
    $display("above %b", v[i +: 4]);
    i = -4;
    $display("below %b", v[i +: 4]);
    i = 'x;
    $display("unknown %b", v[i +: 4]);
    i = 32'b0z;
    $display("one z %b", v[i +: 4]);
  end
endmodule
