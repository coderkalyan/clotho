// 10.6.2: a force lasts until a release is executed on the variable. Releasing one
// variable of a forced concatenation leaves the other forced.
module top;
  logic [7:0] x = 8'h12;
  logic [3:0] hi = 4'h0;
  logic [3:0] lo = 4'h0;

  initial begin
    force {hi, lo} = x;
    #1 $display("forced: %h %h", hi, lo);
    release hi;
    #1 x = 8'h34;
    #1 $display("x changed: %h %h", hi, lo);
    hi = 4'h9;
    lo = 4'h9;
    #1 $display("both written: %h %h", hi, lo);
  end
endmodule
