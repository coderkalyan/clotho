// Without a strength specification an assignment drives (strong1, strong0).
module top;
  logic a;
  wire d = a;
  wire w;
  assign w = a;
  initial begin
    a = 0;
    #1 $display("%v %v", d, w);
    a = 1;
    #1 $display("%v %v", d, w);
    a = 1'bx;
    #1 $display("%v %v", d, w);
    a = 1'bz;
    #1 $display("%v %v", d, w);
  end
endmodule
