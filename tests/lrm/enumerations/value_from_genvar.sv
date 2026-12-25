// 6.19: a value may refer to a genvar; each generate block has its own enumeration.
module top;
  for (genvar i = 0; i < 3; i++) begin : g
    enum {BASE = i * 10, STEP} v;
    initial begin
      #(i + 1);
      v = STEP;
      $display("%0d %0d", BASE, v);
    end
  end
endmodule
