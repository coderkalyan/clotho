// 7.4.5: a write with an invalid index does nothing; it neither wraps around
// nor lands on bit 0.
module t;
  logic [3:0] v = 4'b0000;
  integer     i;
  initial begin
    i = 4;
    v[i] = 1'b1;
    $display("above %b", v);
    i = -1;
    v[i] = 1'b1;
    $display("below %b", v);
    i = 'x;
    v[i] = 1'b1;
    $display("unknown %b", v);
  end
endmodule
