// 6.20.2: a member of an unpacked structure parameter is a constant and follows the override.
package p;
  typedef struct {int w; byte b;} cfg_t;
endpackage
module m #(parameter p::cfg_t C = '{w: 4, b: 1});
  localparam int L = C.w * 2;
  logic [C.w-1:0] v;
  task show();
    $display("%0d %0d %0d", L, $bits(v), C.b);
  endtask
endmodule
module top;
  m u0();
  m #('{w: 6, b: 2}) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
