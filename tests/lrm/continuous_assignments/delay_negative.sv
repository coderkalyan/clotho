// Ruling on 9.4.1 and 10.3.3: a negative delay is a huge unsigned time, so the value does
// not arrive.
module top;
  logic v;
  wire w;
  assign #(-1) v = 1'b1;
  assign #(-1) w = 1'b1;
  initial begin
    #30 $display("v=%b w is 1: %b", v, w === 1'b1);
    $finish;
  end
endmodule
