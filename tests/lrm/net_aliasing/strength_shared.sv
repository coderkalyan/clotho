// Drive strengths meet on the one net unreduced: supply 1 beats strong 0.
module top;
  wire a, b;
  assign (supply1, supply0) a = 1'b1;
  assign b = 1'b0;
  alias a = b;

  initial begin
    #1 $display("a=%v b=%v", a, b);
    $finish;
  end
endmodule
