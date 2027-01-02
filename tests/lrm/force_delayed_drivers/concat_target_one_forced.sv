// A delayed assignment to a concatenation, with one of its variables forced.
// The other variable keeps receiving its bits.
module top;
  logic [15:0] a;
  logic [7:0] hi, lo;
  assign #5 {hi, lo} = a;
  initial begin
    a = 16'h0102;
    #10 force hi = 8'hff;
    #10 a = 16'h1122;
    #10 $display("forced %h %h", hi, lo);
    release hi;
    #10 $display("released %h %h", hi, lo);
    $finish;
  end
endmodule
