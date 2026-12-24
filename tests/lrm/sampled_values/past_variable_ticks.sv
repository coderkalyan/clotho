// number_of_ticks shall be an elaboration-time constant.
module top;
  bit clk;
  int v = 5;
  int k = 3;
  bit ok;

  cover property (@(posedge clk) $past(v, k) == 5) ok = 1;

  initial begin
    v = 20;
    repeat (5) begin
      #5 clk = 1;
      #5 clk = 0;
      v = v + 1;
    end
    $display("ok=%b", ok);
  end
endmodule
