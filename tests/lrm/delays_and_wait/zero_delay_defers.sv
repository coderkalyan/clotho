// 4.4.2.3: #0 resumes the process in the current time slot, after every active
// event, so after both other initial procedures whatever their order.
`timescale 1ns/1ns
module top;
  logic early = 0, late = 0;
  initial early = 1;
  initial begin
    #0 $display("%0d early=%0d late=%0d", $time, early, late);
  end
  initial late = 1;
endmodule
