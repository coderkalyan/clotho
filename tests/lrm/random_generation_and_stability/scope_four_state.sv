// 18.12, 18.3: a 4-state argument that holds x is still a random variable: its
// old value plays no part, and the new one has no x or z, with a constraint or
// without.
module top;
  logic [7:0] v, w;
  int         ok, unknown;

  initial begin
    $display("x before: %0d %0d", $isunknown(v), $isunknown(w));
    ok = std::randomize(v) with { v < 8'd16; };
    $display("ok=%0d", ok);
    $display("x after: %0d", $isunknown(v));
    $display("constraint holds: %b", v < 8'd16);
    repeat (100) begin
      void'(std::randomize(w));
      if ($isunknown(w)) unknown++;
    end
    $display("x or z without a constraint: %0d", unknown);
  end
endmodule
