// 11.5.1: part-select bounds are addresses in the declared range, not
// distances from the least significant bit.
module t;
  logic [11:4] v = 8'b1010_0101;
  initial begin
    $display("read %b", v[9:6]);
    v[5:4] = 2'b10;
    $display("write %b", v);
  end
endmodule
