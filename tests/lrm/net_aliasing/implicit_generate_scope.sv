// An implicit net belongs to the generate block whose alias names it, so
// the two blocks have a net n each and a is not joined to b.
module top;
  wire a, b;
  assign a = 1'b1;
  assign b = 1'b0;
  if (1) begin : g1
    alias a = n;
  end
  if (1) begin : g2
    alias b = n;
  end

  initial begin
    #1 $display("a=%b b=%b g1.n=%b g2.n=%b", a, b, g1.n, g2.n);
    $finish;
  end
endmodule
