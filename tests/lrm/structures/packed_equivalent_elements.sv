// 6.22.2, 7.2.1: a packed structure with a 4-state member is equivalent to a
// 4-state vector of its width, so arrays of the two can be assigned and
// compared.
module t;
  struct packed {
    bit   a;
    logic b;
  } x[2];
  logic [1:0] y[2];

  initial begin
    y[0] = 2'b01;
    y[1] = 2'b10;
    x = y;
    $display("%b %b %b %b", x[0].a, x[0].b, x[1].a, x[1].b);
    $display("%b", x == y);
  end
endmodule
