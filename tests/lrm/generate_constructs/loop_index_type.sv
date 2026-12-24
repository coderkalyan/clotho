// 27.4: the loop index is a signed 32-bit integer whatever the width of its initial value.
module top;
  for (genvar i = 4'hF; i < 16; i++) begin : g
    initial begin
      $display("%0d", i);
      $display("%0d", $bits(i));
      $display("%0d", i - 16 < 0);
    end
  end
endmodule
