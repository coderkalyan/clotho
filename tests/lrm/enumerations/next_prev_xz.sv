// 6.19.5.3, 6.19.5.4: members whose values have x or z are stepped to and from like others.
module top;
  typedef enum logic [1:0] {ZERO = 2'b00, LOW_X = 2'b0x, LOW_Z = 2'b0z, ALL_X = 'x} e_t;
  e_t v;
  initial begin
    v = ZERO;
    for (int i = 0; i < 4; i++) begin
      $display("%b %b %b", v.prev(), v, v.next());
      v = v.next();
    end
  end
endmodule
