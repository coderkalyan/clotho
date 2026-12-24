// number_of_ticks shall be 1 or greater, which a value with an x bit is not.
module top;
  bit clk;
  int v = 5;
  parameter logic [3:0] N = 4'b0x01;
  bit ok;

  cover property (@(posedge clk) $past(v, N) == 5) ok = 1;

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
