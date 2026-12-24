// A port declared input logic is a net, so it may be aliased.
module child(input logic a);
  wire b;
  alias a = b;
endmodule

module top;
  child u(1'b1);

  initial begin
    #1 $display("b=%b", u.b);
    $finish;
  end
endmodule
