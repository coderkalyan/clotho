// 6.19.5, 11.2.1: a method called on a parameter with constant arguments is constant.
module top;
  typedef enum {red, green, blue} color_t;
  localparam color_t P = green;
  localparam color_t Q = P.next();
  localparam color_t R = P.next(2);
  localparam string S = P.name();
  logic [P.num()-1:0] vector;
  initial begin
    $display("next %0d %0d", Q, R);
    $display("name %s", S);
    $display("num %0d", $bits(vector));
  end
endmodule
