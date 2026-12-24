// 23.3.3.5, 28.3.6: a concatenation is split over an array of instances like a vector,
// for outputs as for inputs. Instance u[1] takes bits of both operands of each one.
module top;
  logic [4:0] p = 5'b11010;
  logic [2:0] q = 3'b010;
  wire [4:0] hi;
  wire [2:0] lo;
  invert u[3:0](.a({p, q}), .y({hi, lo}));
  initial #1 $display("hi=%b lo=%b", hi, lo);
endmodule

module invert(input logic [1:0] a, output logic [1:0] y);
  assign y = ~a;
endmodule
