// A 4-state argument of std::randomize() that is x before the call gets a 2-state value that
// satisfies the constraints (18.3, 18.12).
module t;
  logic [3:0] v;
  int ret;

  initial begin
    ret = std::randomize(v) with { v > 8; v[1:0] == 2; };
    $display("returned %0d: known %0d, satisfied %0d", ret, !$isunknown(v),
             v === 4'd10 || v === 4'd14);
  end
endmodule
