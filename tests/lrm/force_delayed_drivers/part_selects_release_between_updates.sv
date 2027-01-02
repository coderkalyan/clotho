// Two delayed assignments drive different parts of one variable. At the release
// one has delivered its new value and the other still has an update in flight.
module top;
  logic [3:0] hi, lo;
  logic [7:0] v;
  assign #5  v[3:0] = lo;
  assign #15 v[7:4] = hi;
  initial begin
    hi = 4'h2;
    lo = 4'h1;
    #20 force v = 8'hff;
    #10 hi = 4'h4;
    lo = 4'h3;
    #8  release v;
    #2  $display("%0d v=%h", $time, v);
    #10 $display("%0d v=%h", $time, v);
    $finish;
  end
endmodule
