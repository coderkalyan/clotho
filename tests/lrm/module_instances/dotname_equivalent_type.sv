// 23.3.2.3: .name needs equivalent types (6.22.2), not matching ones. An explicit
// connection needs only assignment-compatible ones, such as an enum for a vector.
typedef struct packed { logic [3:0] hi, lo; } halves_t;

module top;
  logic [0:7] d = 8'hA1;
  halves_t h = 8'hC3;
  logic [7:0] m[2:0] = '{8'h22, 8'h11, 8'h00};
  enum logic [1:0] {IDLE, BUSY} s = BUSY;
  show u(.d, .h, .m, .s(s));
  initial begin
    #1;
    $display("other range: %h", u.d);
    $display("packed struct: %h", u.h);
    $display("unpacked array: %h %h %h", u.m[0], u.m[1], u.m[2]);
    $display("explicit enum: %b", u.s);
  end
endmodule

module show(input logic [7:0] d, input logic [7:0] h, input logic [7:0] m[3],
            input logic [1:0] s);
endmodule
