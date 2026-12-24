// A change of strength alone causes a display of a net shown with %v, but not of one shown with %b.
module top;
  logic e = 1;
  wire w;

  assign (strong0, strong1) w = e ? 1'b1 : 1'bz;
  assign (pull0, pull1) w = 1'b1;

  initial begin
    $monitor("strength %0d: %v", $time, w);
    #10 e = 0;
    #10 $monitor("value %0d: %b", $time, w);
    #10 e = 1;
    #10 $finish;
  end
endmodule
