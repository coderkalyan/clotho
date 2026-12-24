// 24.3.1, 24.3.2, 4.5: a continuous assignment in a program executes in the
// Reactive region. The design process it triggers runs in the same time slot,
// after the reactive region set is empty.
module top;
  logic r = 0;
  bit tick;
  wire dw1, dw2;
  assign dw1 = r;
  p p_i(dw2, dw1);
  initial begin
    #10 r = 1;
    #0 $display("after inactive: dw2=%b", dw2);
    tick <= 1;
    @(tick) $display("after nba: dw2=%b", dw2);
  end
  always @(dw2) if ($time > 0) $display("dw2 is %b at %0d", dw2, $time);
endmodule

program p(output wire pw2, input wire pw1);
  assign pw2 = pw1;
  initial begin
    @(posedge pw1);
    #0 $display("program after #0");
    #5;
  end
endprogram
