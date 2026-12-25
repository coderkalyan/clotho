// 27.5: begin-end prevents direct nesting, so the inner block's name is in a scope of its own.
module top;
  int u = 7;
  if (1) begin
    if (1) begin : u
      initial begin : p
        $display("%m");
      end
    end
  end
  initial #1 $display("%0d", u);
endmodule
