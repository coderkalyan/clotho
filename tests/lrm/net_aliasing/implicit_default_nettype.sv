// The implicit net has the type that `default_nettype names.
`default_nettype wor
module top;
  wor a;
  alias a = n;
  assign a = 1'b0;
  assign n = 1'b1;

  initial begin
    #1 $display("a=%b n=%b", a, n);
    $finish;
  end
endmodule
