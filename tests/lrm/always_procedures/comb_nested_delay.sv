// 9.2.2.2.2: the restriction covers statements at any depth.
module top;
  int a, y;
  always_comb begin
    y = 0;
    if (a > 0) begin
      for (int j = 0; j < 2; j++) begin
        #1;
      end
    end
  end
endmodule
