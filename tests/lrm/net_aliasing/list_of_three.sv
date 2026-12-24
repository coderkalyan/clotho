// Every member of a list is the same net: a driver on any is seen on all, and
// nothing is kept once all drivers let go.
module top;
  wire a, b, c;
  logic da, db, dc;
  assign a = da;
  assign b = db;
  assign c = dc;
  alias a = b = c;

  initial begin
    da = 1'bz; db = 1'bz; dc = 1'b1;
    #1 $display("c driven: %b%b%b", a, b, c);
    dc = 1'bz; db = 1'b0;
    #1 $display("b driven: %b%b%b", a, b, c);
    db = 1'bz; da = 1'b1;
    #1 $display("a driven: %b%b%b", a, b, c);
    da = 1'bz;
    #1 $display("none driven: %b%b%b", a, b, c);
    $finish;
  end
endmodule
