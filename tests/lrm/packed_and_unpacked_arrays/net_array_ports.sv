module inv(input logic [3:0] a, output logic [3:0] y);
  assign y = ~a;
endmodule

module top;
  wire [3:0] w [0:3];
  assign w[0] = 4'h1;
  for (genvar g = 0; g < 3; g++) begin : stage
    inv u (.a(w[g]), .y(w[g + 1]));
  end
  initial begin
    #1;
    $display("%h %h %h %h", w[0], w[1], w[2], w[3]);
  end
endmodule
