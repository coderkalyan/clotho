// 7.12.3, 13.4.1: reducing packed structures returns the structure type, with its members.
module top;
  typedef struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } pair_t;
  pair_t a[] = '{8'h12, 8'h48};
  logic [3:0] y;
  initial begin
    y = a.or().hi;
    $display("hi=%h", y);
    y = a.or().lo;
    $display("lo=%h", y);
  end
endmodule
