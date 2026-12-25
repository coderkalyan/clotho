// 11.4.12, Table 11-1: any integral operand is legal and contributes the
// width of its type. A typed parameter and an enumeration name have a size,
// so they are not unsized constants.
module t;
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;
  typedef enum logic [2:0] { RED = 3'd1, BLUE = 3'd5 } color_t;
  localparam int K = 3;
  pair_t  p = 8'hA6;
  color_t c = RED;
  int     n = -2;
  initial begin
    $display("%b", {p, BLUE, c});
    $display("%h", {K, n});
  end
endmodule
