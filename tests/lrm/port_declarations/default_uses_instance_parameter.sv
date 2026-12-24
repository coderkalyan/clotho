// A default port value that uses a module parameter follows each instance's value.
module m #(parameter int P = 3)(output wire [7:0] q, input wire [7:0] a = P * 2);
  assign q = a;
endmodule

module top;
  wire [7:0] q1, q2;
  m u1(.q(q1));
  m #(.P(5)) u2(.q(q2));
  initial begin
    #1;
    $display("%0d %0d", q1, q2);
  end
endmodule
