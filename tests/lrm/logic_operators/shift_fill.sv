// 11.4.10: only >>> of a signed operand fills with the sign bit; every other
// shift fills with zeros, and <<< does not keep the sign bit.
module t;
  logic signed [7:0] s = 8'sb10010110;
  logic        [7:0] u = 8'b10010110;
  initial begin
    $display("signed <<  2: %b", s << 2);
    $display("signed <<< 2: %b", s <<< 2);
    $display("signed >>  2: %b", s >> 2);
    $display("signed >>> 2: %b", s >>> 2);
    $display("unsigned >>> 2: %b", u >>> 2);
  end
endmodule
