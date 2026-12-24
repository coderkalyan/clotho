// 11.4.13 with 11.4.4: ranges use the relational operators, so x is never a wildcard there.
module top;
  logic [3:0] val;
  logic [3:0] low = 4'b0x00;
  logic [3:0] high = 4'b1xxx;
  logic [3:0] unknown = 4'bxxxx;
  initial begin
    val = 4'b00x1;
    $display("left %b", val inside {[4'd0:4'd9]});
    val = 4'd5;
    $display("low bound %b", val inside {[low:4'd9]});
    $display("high bound %b", val inside {[4'd1:high]});
    // Ruling on 11.4.13: a value on the wrong side of one bound is outside, whatever the other bound is.
    val = 4'd7;
    $display("low bound, value above the high one %b", val inside {[unknown:4'd5]});
  end
endmodule
