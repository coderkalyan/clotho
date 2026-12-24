// 4.5: an assignment executed by a process that an update woke joins a later NBA
// iteration, after the Active and Inactive events that come first.
module top;
  logic a = 1'b0;
  logic b = 1'b0;

  always @(a) begin
    b <= 1'b1;
    #0 $display("after #0 b=%b", b);
  end

  initial begin
    #1 a <= 1'b1;
    #1 $display("later b=%b", b);
  end
endmodule
