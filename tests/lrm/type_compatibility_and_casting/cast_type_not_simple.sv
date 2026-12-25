// A cast names a simple type; a type with dimensions needs a typedef.
module top;
  logic [7:0] x;
  logic [3:0] y;
  initial begin
    y = logic [3:0]'(x);
    $display("done");
  end
endmodule
