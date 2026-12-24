// An associative array is packed in the order of its indices, not of insertion.
module top;
  typedef logic [23:0] three_t;
  byte aa [int];
  initial begin
    aa[5] = 8'h33;
    aa[-1] = 8'h11;
    aa[2] = 8'h22;
    $display("%h", three_t'(aa));
  end
endmodule
