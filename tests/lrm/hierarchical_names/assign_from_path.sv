// 23.6: a continuous assignment follows a variable it reads through a path.
module leaf;
  int v = 1;
  initial #2 v = 2;
endmodule

module top;
  leaf u();
  wire [31:0] y;
  assign y = u.v;

  initial begin
    #1 $display("before %0d", y);
    #2 $display("after %0d", y);
  end
endmodule
