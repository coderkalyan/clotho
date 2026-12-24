// An alias may stand in a generate block. It names a net of the enclosing
// module there, with the loop index as a constant select.
module top;
  wire [3:0] bus;
  wire [3:0] d = 4'b0010;
  for (genvar i = 0; i < 4; i++) begin : g
    wire n;
    assign n = d[i];
    alias bus[3 - i] = n;
  end

  initial begin
    #1 $display("bus=%b", bus);
    $finish;
  end
endmodule
