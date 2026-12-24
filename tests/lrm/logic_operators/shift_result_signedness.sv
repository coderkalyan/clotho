// 11.4.10: >>> fills with the sign bit if the result type is signed. The rest of
// the expression can make it unsigned; the count and the target cannot.
module t;
  logic signed [7:0] s = 8'sb10010000;
  logic        [7:0] zero = 8'd0;
  logic        [1:0] ucount = 2'd2;
  logic        [7:0] r;
  logic one = 1'b1;
  initial begin
    r = s >>> 2;
    $display("unsigned target: %b", r);
    r = s >>> ucount;
    $display("unsigned count: %b", r);
    r = (s >>> 2) + zero;
    $display("plus unsigned: %b", r);
    r = one ? s >>> 2 : zero;
    $display("other arm unsigned: %b", r);
  end
endmodule
