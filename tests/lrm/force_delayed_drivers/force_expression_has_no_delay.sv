// The delay belongs to the continuous assignment. A force, a change of its
// expression and a second force take effect without it, and none of them
// replaces the value that the continuous assignment delivered.
module top;
  logic [7:0] a, b, v;
  assign #5 v = a;
  initial begin
    a = 8'h11;
    b = 8'haa;
    #10 force v = b;
    #1  $display("%0d v=%h", $time, v);
    #9  b = 8'hbb;
    #1  $display("%0d v=%h", $time, v);
    #9  force v = 8'hcc;
    #1  $display("%0d v=%h", $time, v);
    #9  release v;
    #1  $display("%0d v=%h", $time, v);
    $finish;
  end
endmodule
