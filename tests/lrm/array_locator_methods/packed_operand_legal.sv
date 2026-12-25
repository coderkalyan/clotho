// The legal twin of packed_operand: the same bits in an unpacked array (7.12.1).
module top;
  logic v[4] = '{1'b0, 1'b1, 1'b1, 1'b0};
  logic r[$];
  initial begin
    r = v.find(x) with (x == 1'b1);
    $display("size %0d", r.size());
  end
endmodule
