// 9.4: a delay control has one delay. The list of rise, fall and turn-off delays
// belongs to gates, nets and continuous assignments.
`timescale 1ns/1ns
module top;
  initial begin
    #(5, 6) $display("%0d", $time);
  end
endmodule
