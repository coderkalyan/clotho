// An update released by an event lands between plain ones that overlap it on either side.
// Ruling on 4.6 b), 10.4.2 and 15.5.1: the update is created when the event occurs. The text
// leaves this open.
module t;
  event e;
  logic [7:0] x = 8'h00;
  initial begin
    x[3:2] <= 2'b11;
    x[3:0] <= @e 4'b0001;
    -> e;
    x[1:0] <= 2'b10;
    #1 $display("x=%h", x);
  end
endmodule
