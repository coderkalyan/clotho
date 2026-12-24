// 11.5.1, 7.4.5: each dimension has its own bounds. Bit 8 of an 8-bit element
// is out of range; it is not bit 0 of the next element, read or written.
module t;
  logic [3:0][7:0] p;
  int              j;
  initial begin
    p = 32'hFFFF_FFFF;
    j = 8;
    $display("read bit %b", p[0][j]);
    j = 6;
    $display("read part %b", p[0][j +: 4]);
    p = 32'h0000_0000;
    j = 8;
    p[0][j] = 1'b1;
    $display("write bit %h", p);
    p = 32'h0000_0000;
    j = 6;
    p[0][j +: 4] = 4'hF;
    $display("write part %h", p);
  end
endmodule
