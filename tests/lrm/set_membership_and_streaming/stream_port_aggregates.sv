// 23.3.3, 11.4.14: a stream can be connected to an unpacked port: packed into an input, unpacked from an output.
package p;
  typedef struct {
    logic [7:0] a;
    logic [15:0] b;
  } rec_t;
endpackage

module child import p::*; (
  input logic [7:0] arr [2],
  input rec_t r,
  output logic [7:0] o [2]
);
  assign o = '{8'h12, 8'h34};
  initial begin
    #1 $display("array input %h %h", arr[0], arr[1]);
    $display("struct input %h %h", r.a, r.b);
  end
endmodule

module top;
  logic [15:0] v = 16'h1234;
  logic [23:0] w = 24'h112233;
  logic [7:0] x, y;
  child c(.arr({<<8{v}}), .r({>>{w}}), .o({<<8{x, y}}));
  initial #2 $display("array output %h %h", x, y);
endmodule
