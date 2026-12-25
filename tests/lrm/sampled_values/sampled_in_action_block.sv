// In an action block $sampled gives the values the assertion was evaluated on.
module top;
  bit clk;
  logic a = 0, b = 1;

  assert property (@(posedge clk) a == b)
    else $display("current: a=%b b=%b sampled: a=%b b=%b",
                  a, b, $sampled(a), $sampled(b));

  initial begin
    #10 b = 0;
    clk = 1;
    #10;
  end
endmodule
