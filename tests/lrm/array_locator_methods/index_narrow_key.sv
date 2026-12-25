// index has the width of the associative index type: 15 + 1 is 0 in 4 bits (7.12.4).
module top;
  int aa[bit [3:0]];
  int r[$];
  initial begin
    aa[4'd15] = 1;
    aa[4'd3] = 2;
    r = aa.find(x) with (x.index + 4'd1 == 4'd0);
    $display("size %0d value %0d", r.size(), r[0]);
  end
endmodule
