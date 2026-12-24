// Ruling on 10.3.4: a drive strength on a vector net applies to each of its bits. On a
// supply net it is accepted without effect, so the net keeps its value.
module top;
  wire [1:0] w;
  assign (pull1, pull0) w = 2'b11;
  assign w = 2'b00;
  wire (pull1, pull0) [1:0] d = 2'b11;
  assign d = 2'b00;
  supply0 g;
  assign (supply1, supply0) g = 1'b1;
  initial begin
    #1;
    $display("vector, assign       %b", w);
    $display("vector, declaration  %b", d);
    $display("supply0 net          %b", g);
  end
endmodule
