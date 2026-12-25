// 20.9: $countbits and $countones return int, which is signed; the other
// three return bit, one bit wide.
module top;
  logic [3:0] v;
  initial begin
    v = 4'b0001;
    $display("countbits difference %0d", $countbits(v, '1) - 3);
    $display("countones negative %b", $countones(v) - 3 < 0);
    $display("int bits %0d %0d", $bits($countbits(v, '1)), $bits($countones(v)));
    $display("concatenated %b", {$onehot(v), $onehot0(v), $isunknown(v)});
  end
endmodule
