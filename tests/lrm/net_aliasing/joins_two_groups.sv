// Aliases are cumulative: the last one joins two pairs into one net.
module top;
  wire a, b, c, d;
  logic da, dd;
  assign a = da;
  assign d = dd;
  alias a = b;
  alias c = d;
  alias b = c;

  initial begin
    da = 1'bz; dd = 1'b1;
    #1 $display("d driven: %b%b%b%b", a, b, c, d);
    da = 1'b0; dd = 1'bz;
    #1 $display("a driven: %b%b%b%b", a, b, c, d);
    $finish;
  end
endmodule
