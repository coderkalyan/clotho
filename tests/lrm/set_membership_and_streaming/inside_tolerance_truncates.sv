// 11.4.13: an integral A truncates the tolerance; 11.8.2: A*B has its own width, here 8 bits, before it is real.
module top;
  logic [7:0] centre = 8'd100;
  logic [7:0] percent = 8'd50;
  logic [7:0] u;
  initial begin
    for (int i = 5; i <= 9; i++)
      $display("%0d absolute %b relative %b", i, i inside {[7 +/- 1.75]}, i inside {[7 +%- 25]});
    u = 101;
    $display("%0d 8-bit product %b", u, u inside {[centre +%- percent]});
    u = 102;
    $display("%0d 8-bit product %b", u, u inside {[centre +%- percent]});
  end
endmodule
