// 27.6: every generate construct takes a number, including one whose block is named.
module top;
  if (1) begin
    initial begin : p
      #1 $display("%m");
    end
  end
  if (1) begin : named
  end
  for (genvar i = 0; i < 2; i++) begin
    initial begin : p
      #(2 + i) $display("%m");
    end
  end
endmodule
