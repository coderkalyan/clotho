// 9.2.2.2.1, 11.5.3: a constant part-select of a vector is a static prefix, so
// only a change of the selected bits triggers.
module top;
  logic [7:0] v = 8'h00;
  logic [1:0] y;

  always_comb begin
    y = v[3:2];
    if ($time > 0) $display("run at %0d", $time);
  end

  initial begin
    #1 v[1] = 1'b1;
    #1 v = 8'hF3;
    #1 v[2] = 1'b1;
  end
endmodule
