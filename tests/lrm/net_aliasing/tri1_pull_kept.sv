// Aliased tri1 nets keep the pull that tri1 places on an undriven net.
module top;
  tri1 a, b;
  logic d;
  assign a = d;
  alias a = b;

  initial begin
    d = 1'bz;
    #1 $display("undriven: %v %v", a, b);
    d = 1'b0;
    #1 $display("driven: %v %v", a, b);
    $finish;
  end
endmodule
