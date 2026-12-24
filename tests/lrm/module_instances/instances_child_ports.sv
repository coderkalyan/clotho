// 23.3.2, 23.3.3: two instances of a module each pass values through their own child. A
// change at the input of one instance leaves the other as it is.
module child(input logic [7:0] d, output logic [7:0] q);
  assign q = d + 8'd1;
endmodule

module twin(input logic [7:0] x, output logic [7:0] y);
  logic [7:0] m;
  child c(.d(x), .q(m));
  assign y = m + 8'd100;
endmodule

module top;
  logic [7:0] x0 = 8'd0, x1 = 8'd0;
  wire [7:0] y0, y1;
  twin t0(.x(x0), .y(y0));
  twin t1(.x(x1), .y(y1));
  initial begin
    #1 $display("at start: %0d %0d", y0, y1);
    x0 = 8'd5;
    #1 $display("first changed: %0d %0d", y0, y1);
    x1 = 8'd20;
    #1 $display("second changed: %0d %0d", y0, y1);
    x0 = 8'd6;
    x1 = 8'd21;
    #1 $display("both changed: %0d %0d", y0, y1);
  end
endmodule
